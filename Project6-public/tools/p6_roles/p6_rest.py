#!/usr/bin/env python3
"""p6_rest.py - translate between Project 6 shader hashes and REST (ReshadeEffectShaderToggler) hashes.

REST identifies a shader by plain CRC32 (polynomial 0xEDB88320) of the ENTIRE DXBC bytecode as passed to CreateShader
(source: REST Main.cpp `compute_crc32(shaderDesc.code, shaderDesc.code_size)`). Project 6 hashes are 3DMigoto 64-bit hashes,
so translating needs the original DXBC bytes, which the runtime can write (see files/dxbc_request).

  python p6_rest.py crc-table --bins <folder with ps-<hash>.bin / vs-... / cs-...> --out table.csv
  python p6_rest.py rest-values --table table.csv --roles roles.json          -> role -> REST decimal hash (what REST would need)
  python p6_rest.py decode --ini ReshadeEffectShaderToggler.ini [--table table.csv] [--roles roles.json]
                                                                  -> every group/shader in a REST ini, with our hash and role where known
  python p6_rest.py emit --ini <existing REST ini> --table table.csv --roles roles.json --out new.ini
                                                                  -> copy of the ini with the 'Motion vectors', 'Normals' and 'Decal Normals' group hashes recomputed from the roles
  python p6_rest.py selftest
Nothing here touches the game or any ini; it only reads files and prints/writes CSV."""
import os, re, sys, csv, json, zlib, argparse, tempfile, configparser, collections


def crc32_dxbc(b):
    return zlib.crc32(b) & 0xFFFFFFFF


def cmd_crc_table(a):
    rows = []
    for fn in sorted(os.listdir(a.bins)):
        m = re.match(r'(ps|vs|cs|gs|hs|ds)-([0-9a-f]{16})\.bin$', fn)
        if not m:
            continue
        b = open(os.path.join(a.bins, fn), 'rb').read()
        if b[:4] != b'DXBC':
            print('warning: %s is not a DXBC container' % fn)
        rows.append(dict(stage=m.group(1), hash=m.group(2), crc32_dec=crc32_dxbc(b), crc32_hex='%08x' % crc32_dxbc(b), size=len(b)))
    with open(a.out, 'w', newline='') as f:
        w = csv.DictWriter(f, fieldnames=['stage', 'hash', 'crc32_dec', 'crc32_hex', 'size'])
        w.writeheader(); w.writerows(rows)
    print('wrote %s (%d shaders)' % (a.out, len(rows)))


def load_table(p):
    return list(csv.DictReader(open(p))) if p else []


def role_index(roles_path):
    """hash -> list of role names, from a roles.json made by p6_roles.py"""
    idx = collections.defaultdict(list)
    if not roles_path:
        return idx
    roles = json.load(open(roles_path))['roles']
    for k, v in roles.items():
        if not isinstance(v, dict):
            continue
        if v.get('hash'):
            idx[v['hash']].append(k)
        for c in v.get('candidates', []):
            idx[c['hash']].append(k + ' (candidate)')
        for key in ('top_ps', 'top_vs'):
            for c in v.get(key, []):
                idx[c['hash']].append('%s.%s' % (k, key))
    return idx


def cmd_rest_values(a):
    tab = {r['hash']: r for r in load_table(a.table)}
    idx = role_index(a.roles)
    print('%-20s %-18s %-6s %s' % ('role', '3DMigoto hash', 'stage', 'REST hash (decimal)'))
    for h, names in idx.items():
        r = tab.get(h)
        for n in names:
            print('%-20s %-18s %-6s %s' % (n, h, r['stage'] if r else '?', r['crc32_dec'] if r else '(no bytecode collected)'))


def parse_rest_ini(path):
    cp = configparser.RawConfigParser(); cp.optionxform = str
    cp.read(path, encoding='utf-8')
    groups = []
    n = int(cp.get('General', 'AmountGroups', fallback='0'))
    for i in range(n):
        g = dict(index=i, name=cp.get('Group%d' % i, 'Name', fallback='?'), binding=cp.get('Group%d' % i, 'TextureBindingName', fallback=''),
                 provide=cp.get('Group%d' % i, 'ProvideTextureBinding', fallback=''), rt_index=cp.get('Group%d' % i, 'BindingRenderTargetIndex', fallback=''),
                 shaders=[], constants=[])
        for stage, sec in (('ps', 'PixelShaders'), ('vs', 'VertexShaders'), ('cs', 'ComputeShaders')):
            s = 'Group%d_%s' % (i, sec)
            if cp.has_section(s):
                for j in range(int(cp.get(s, 'AmountHashes', fallback='0'))):
                    g['shaders'].append((stage, int(cp.get(s, 'ShaderHash%d' % j))))
        s = 'Group%d_Constants' % i
        if cp.has_section(s):
            for j in range(int(cp.get(s, 'AmountConstants', fallback='0'))):
                g['constants'].append((cp.get(s, 'Variable%d' % j), int(cp.get(s, 'Offset%d' % j))))
        groups.append(g)
    return groups


def cmd_decode(a):
    groups = parse_rest_ini(a.ini)
    by_crc = {int(r['crc32_dec']): r for r in load_table(a.table)}
    idx = role_index(a.roles)
    known = unknown = 0
    for g in groups:
        print('Group%d "%s"  provides=%s binding=%s rtIndex=%s' % (g['index'], g['name'], g['provide'], g['binding'] or '-', g['rt_index']))
        for stage, h in g['shaders']:
            r = by_crc.get(h)
            if r:
                known += 1
                print('    %s %-10d -> 3DMigoto %s  roles: %s' % (stage, h, r['hash'], ', '.join(idx.get(r['hash'], [])) or '(none known)'))
            else:
                unknown += 1
                print('    %s %-10d (0x%08x) -> not in the collected table' % (stage, h, h))
        for name, off in g['constants']:
            print('    constant %-16s offset %d (row %d)' % (name, off, off // 16))
    print('\n%d shader hashes resolved, %d unresolved (collect more DXBC: files/dxbc_request)' % (known, unknown))
    if by_crc and a.roles:
        ini_hashes = {h for g in groups for _, h in g['shaders']}
        missing = [(r['hash'], idx[r['hash']]) for r in by_crc.values() if r['hash'] in idx and int(r['crc32_dec']) not in ini_hashes]
        print('\nShaders we identified by role whose REST hash is NOT in this ini (ini may be stale for this game version):')
        for h, names in missing:
            print('   %s  %s  REST hash %s' % (h, ', '.join(names), [r['crc32_dec'] for r in by_crc.values() if r['hash'] == h][0]))


GROUP_MAP = {'Motion vectors': ('cs', 'mv_builder_cs'), 'Normals': ('ps', 'gbuffer_clear_ps'),   # REST group name -> (stage, role); CRC match 2026-12-12
             'Decal Normals': ('ps', 'decal_camera_ps')}                                     # CRC match 2026-12-21


def role_hash(roles, role):
    if role == 'decal_camera_ps':
        # the one decal-pass pixel shader that also binds the camera buffer; anything but exactly one is left unresolved
        both = {c['hash'] for c in (roles.get('decal_pass') or {}).get('top_ps', [])} & \
               {c['hash'] for c in (roles.get('camera_ps') or {}).get('candidates', [])}
        return both.pop() if len(both) == 1 else None
    return (roles.get(role) or {}).get('hash')


def cmd_emit(a):
    """copy a REST ini, replacing the shader hash of the groups we can find by structure with CRC32(DXBC) of the roles' shaders"""
    roles = json.load(open(a.roles))['roles']
    by_hash = {r['hash']: r for r in load_table(a.table)}
    lines = open(a.ini, encoding='utf-8', errors='replace', newline='').read().split('\n')
    groups = parse_rest_ini(a.ini)
    changes = []
    for g in groups:
        if g['name'] not in GROUP_MAP:
            continue
        stage, role = GROUP_MAP[g['name']]
        rh = role_hash(roles, role)
        t = by_hash.get(rh)
        if not t:
            print('group "%s": role %s = %s has no collected bytecode -> unchanged' % (g['name'], role, rh)); continue
        sec = {'ps': 'PixelShaders', 'cs': 'ComputeShaders'}[stage]
        header = '[Group%d_%s]' % (g['index'], sec)
        in_sec = False
        for i, l in enumerate(lines):
            ls = l.strip()
            if ls.startswith('['):
                in_sec = (ls == header)
            elif in_sec and ls.startswith('ShaderHash0='):
                old = int(ls.split('=')[1]); new = int(t['crc32_dec'])
                if old != new:
                    lines[i] = l.split('=')[0] + '=' + str(new) + ('\r' if l.endswith('\r') else '')
                changes.append((g['name'], role, rh, old, new))
    open(a.out, 'w', encoding='utf-8', newline='').write('\n'.join(lines))
    for name, role, rh, old, new in changes:
        print('group %-14s role %-18s %s  REST hash %s -> %s %s' % (name, role, rh, old, new, '(unchanged: ini is current)' if old == new else '(UPDATED)'))
    print('wrote', a.out)


def cmd_selftest(a):
    with tempfile.TemporaryDirectory() as d:
        blob = b'DXBC' + bytes(range(60))
        open(os.path.join(d, 'cs-5b00b9b850c339a0.bin'), 'wb').write(blob)
        open(os.path.join(d, 'ps-cec1fb47486a0e52.bin'), 'wb').write(b'DXBC' + b'x' * 40)
        assert crc32_dxbc(blob) == zlib.crc32(blob) & 0xFFFFFFFF
        a2 = argparse.Namespace(bins=d, out=os.path.join(d, 't.csv')); cmd_crc_table(a2)
        t = load_table(a2.out); assert len(t) == 2 and t[0]['hash'] == '5b00b9b850c339a0' and int(t[0]['crc32_dec']) == crc32_dxbc(blob)
        ini = os.path.join(d, 'r.ini')
        open(ini, 'w').write('[General]\nAmountGroups=1\n[Group0]\nName=Motion vectors\nProvideTextureBinding=True\nTextureBindingName=MOTIONVECTORS\nBindingRenderTargetIndex=0\n'
                             '[Group0_ComputeShaders]\nShaderHash0=%d\nAmountHashes=1\n[Group0_PixelShaders]\nAmountHashes=0\n[Group0_VertexShaders]\nAmountHashes=0\n[Group0_Constants]\nAmountConstants=0\n' % crc32_dxbc(blob))
        g = parse_rest_ini(ini); assert g[0]['shaders'] == [('cs', crc32_dxbc(blob))] and g[0]['binding'] == 'MOTIONVECTORS'
        print('selftest OK')


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0]); sub = ap.add_subparsers(dest='cmd', required=True)
    c = sub.add_parser('crc-table'); c.add_argument('--bins', required=True); c.add_argument('--out', required=True)
    r = sub.add_parser('rest-values'); r.add_argument('--table', required=True); r.add_argument('--roles', required=True)
    d = sub.add_parser('decode'); d.add_argument('--ini', required=True); d.add_argument('--table'); d.add_argument('--roles')
    e = sub.add_parser('emit'); e.add_argument('--ini', required=True); e.add_argument('--table', required=True); e.add_argument('--roles', required=True); e.add_argument('--out', required=True)
    sub.add_parser('selftest')
    a = ap.parse_args()
    {'crc-table': cmd_crc_table, 'rest-values': cmd_rest_values, 'decode': cmd_decode, 'emit': cmd_emit, 'selftest': cmd_selftest}[a.cmd](a)
