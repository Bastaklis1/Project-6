#!/usr/bin/env python3
"""p6_find_ao.py - find the game's own ambient-occlusion texture and where to fold ours into it.

  python p6_find_ao.py --digest digest.zip --roles roles.json [--digest ... --roles ...] --out ao_hooks.json

Rule (structural, no fixed texture hash): the AO texture is the one lighting_ps input that exactly one draw writes.
Hooks: every shader that reads it after the hair layer. Each records the slot holding the AO texture and, where the
roles file knows it, the slot holding the solid-scene normals (G-buffer o0)."""
import argparse, collections, json, re, sys, zipfile


def draws(text):
    """draw number -> (pixel shader hash, render target hashes, {slot: texture hash})"""
    ps, rt, srv, mode, out = None, [], {}, None, {}
    for line in text.split('\n'):
        m = re.match(r'^(\d{6}) (\w+)\((.*)', line)
        if m:
            n, fn, args = int(m[1]), m[2], m[3]
            mode = None
            if fn == 'PSSetShader':
                h = re.search(r'hash=(\w+)', args)
                ps = h[1] if h else None
            elif fn == 'OMSetRenderTargets':
                rt, mode = [], 'rt'
            elif fn == 'PSSetShaderResources':
                a = int(re.search(r'StartSlot:(\d+)', args)[1])
                for i in range(a, a + int(re.search(r'NumViews:(\d+)', args)[1])):
                    srv.pop(i, None)
                mode = 'srv'
            elif fn.startswith('Draw'):
                out[n] = (ps, tuple(rt), dict(srv))
            continue
        h = re.search(r'^\s+(\w+): .*hash=(\w+)', line)
        if h and mode == 'rt' and h[1] != 'D':
            rt.append(h[2])
        elif h and mode == 'srv' and h[1].isdigit():
            srv[int(h[1])] = h[2]
    return out


def find(text, roles):
    """returns [{hash, ao, normal}] or [] when the rule does not give exactly one answer"""
    D = draws(text)
    lp = roles['lighting_ps']
    start, end = roles['decal_pass']['draws']
    lit = next((n for n in sorted(D) if D[n][0] == lp['hash'] and n > end), None)
    if lit is None:
        return []
    writes = collections.Counter(h for v in D.values() for h in v[1])
    ao = [(s, t) for s, t in D[lit][2].items() if writes[t] == 1]
    if len(ao) != 1:
        return []
    ao_slot, tex = ao[0]
    slots = {lp['hash']: lp['slots']}
    for c in roles['light_volume_ps']['candidates']:
        slots[c['hash']] = c['slots']
    normal = lambda h: next((s for s, o in slots.get(h, {}).items() if o == 'o0'), None)
    hooks = {}
    for n in sorted(k for k in D if k > end):
        ps, _, srv = D[n]
        where = [s for s, t in srv.items() if t == tex]
        if not where or not ps:
            continue
        h = {'hash': ps, 'ao': 'ps-t%d' % where[0], 'normal': normal(ps)}
        if len(where) != 1 or hooks.setdefault(ps, h) != h:
            hooks[ps] = None                     # slot not constant: leave this shader alone
    out = [h for h in hooks.values() if h]
    return out if any(h['normal'] for h in out) else []


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--digest', action='append', required=True)
    ap.add_argument('--roles', action='append', required=True)
    ap.add_argument('--out', required=True)
    a = ap.parse_args()
    if len(a.digest) != len(a.roles):
        sys.exit('give one --roles per --digest, in the same order')
    hooks = {}
    for d, r in zip(a.digest, a.roles):
        text = zipfile.ZipFile(d).read('log.txt').decode('utf-8', 'replace')
        found = find(text, json.load(open(r))['roles'])
        print(d, '->', found or 'NOTHING FOUND')
        for h in found:
            old = hooks.setdefault(h['hash'], h)
            if old['ao'] != h['ao']:
                sys.exit('captures disagree about ' + h['hash'])
            old['normal'] = old['normal'] or h['normal']
    json.dump({'hooks': list(hooks.values())}, open(a.out, 'w'), indent=1)
    sys.exit(0 if hooks else 1)


if __name__ == '__main__':
    main()
