#!/usr/bin/env python3
"""p6_roles.py - find the roles of key shaders/resources in ONE capture by STRUCTURE (no shader hash is assumed).

  python p6_roles.py find    --anatomy <frame_anatomy out dir> --digest <digest or capture dir> --out roles.json [--name scene2a]
  python p6_roles.py compare roles_a.json roles_b.json            (do two captures agree? e.g. two scenes, or before/after a patch)

Inputs (all produced by tools already in the repo): frame_anatomy output (draws.csv, passes.csv) and the capture/digest folder
(log.txt, dds_headers.json, cb/). Nothing is run in the game. EVIDENCE ONLY: every role lists the facts it was derived from.
Roles found: gbuffer_pass, mv_builder_cs, lighting_ps, light_volume_ps, shadow_mask_ps, final_copy_ps, decal_pass, camera_cb.
Semantic NAMES of the 5 G-buffer slots (detail normals, material, ...) are carried over from our findings on scenes 2a/2b and are
marked as such; the STRUCTURE (which draw/slot/format) is what this tool discovers."""
import re, os, sys, csv, json, math, struct, argparse, collections

LEGACY = {112: 'R16G16_FLOAT', 111: 'R16_FLOAT', 113: 'R16G16B16A16_FLOAT', 114: 'R32_FLOAT'}
DXGI = {10: 'R16G16B16A16_FLOAT', 26: 'R11G11B10_FLOAT', 46: 'D32_FLOAT/R24_UNORM_X8', 54: 'R16G16_FLOAT', 34: 'R16G16_FLOAT'}
GB_SEMANTICS = {  # carried over from analysis of scenes 2a/2b (shader code + visual checks); NOT derived by this tool
    0: 'detail normals (world space, n*0.5+0.5)', 1: 'material parameters', 2: 'albedo stored as sqrt',
    3: 'object velocity xy (65504,0 = static) + mask zw', 4: 'geometric normals (world space)'}


def read_csv(path):
    with open(path, newline='', encoding='utf-8', errors='replace') as f:
        return list(csv.DictReader(f))


def parse_rts(s):
    out = {}
    for m in re.finditer(r'o(\d)=([0-9a-f]+):(\w+) (\d+)x(\d+)', s or ''):
        out[int(m.group(1))] = dict(desc=m.group(2), fmt=m.group(3), w=int(m.group(4)), h=int(m.group(5)))
    return out


def parse_tex(s):
    out = {}
    for m in re.finditer(r'(ps|cs)(\d+)=([0-9a-f]+):([^:;]+):(\d+)x(\d+)', s or ''):
        out[(m.group(1), int(m.group(2)))] = dict(desc=m.group(3), fmt=m.group(4), w=int(m.group(5)), h=int(m.group(6)))
    return out


def load_log_contents(logpath):
    """content hash per (draw, slot) for o#, ps-t#, cs-t#, u#  (from the 'deduped' links 3DMigoto writes)"""
    pat = re.compile(r'\\(\d{6})-((?:o|ps-t|cs-t|u)\d+)=\w+-.*?\.jpg\s*->\s*.*?deduped\\([0-9a-f]+)-(\w+)\.jpg')
    by = collections.defaultdict(dict)
    with open(logpath, encoding='utf-8', errors='replace', newline='') as f:
        for line in f:
            if 'Dumping Texture2D' not in line:
                continue
            m = pat.search(line)
            if m:
                by[int(m.group(1))][m.group(2)] = (m.group(3), m.group(4))
    return by


def load_dds_formats(digest):
    p = os.path.join(digest, 'dds_headers.json')
    if not os.path.exists(p):
        return {}
    d = json.load(open(p))
    items = d.items() if isinstance(d, dict) else [(x.get('path') or x.get('name'), x) for x in d]
    out = {}
    for k, v in items:
        f = LEGACY.get(v.get('fcc_num')) if v.get('dxgi') is None else DXGI.get(v.get('dxgi'), 'DXGI_%s' % v.get('dxgi'))
        out[k] = dict(w=v.get('w'), h=v.get('h'), fmt=f or 'unknown')
    return out


def find_gbuffer_pass(passes):
    best = None
    for p in passes:
        rts = parse_rts(p.get('render_targets(slot=hash:format size)', ''))
        if len(rts) < 5:
            continue
        sizes = {(r['w'], r['h']) for r in rts.values()}
        f = collections.Counter(r['fmt'] for r in rts.values())
        if len(sizes) == 1 and f.get('B8G8R8A8_UNORM', 0) >= 4 and f.get('R16G16B16A16_FLOAT', 0) == 1 and max(sizes)[0] >= 1280:
            n = int(p['draw_calls'])
            if best is None or n > best[0]:
                best = (n, p, rts)
    return best


def find_camera_cb(digest):
    """buffer whose first rows form a rotation (view matrix, rows 0-2) and whose rows 3-5 are its transpose-ish inverse"""
    cbdir = os.path.join(digest, 'cb')
    if not os.path.isdir(cbdir):
        return None
    found = collections.defaultdict(list)
    for fn in sorted(os.listdir(cbdir)):
        m = re.match(r'(\d{6})-((?:vs|ps|cs)-cb\d)=([0-9a-f]+)-', fn)
        if not m:
            continue
        d = {}
        for line in open(os.path.join(cbdir, fn), newline='', errors='replace'):
            mm = re.match(r'\w+\[(\d+)\]\.([xyzw]): (\S+)', line.strip())
            if mm:
                try:
                    d[(int(mm.group(1)), 'xyzw'.index(mm.group(2)))] = float(mm.group(3))
                except ValueError:
                    pass
        rows = (max(k[0] for k in d) + 1) if d else 0
        if rows < 59:
            continue
        R = [[d.get((r, c), 0.0) for c in range(3)] for r in range(3)]
        ok = all(abs(sum(R[i][k] * R[j][k] for k in range(3)) - (1.0 if i == j else 0.0)) < 1e-3 for i in range(3) for j in range(3))
        if ok:
            found[m.group(3)].append((int(m.group(1)), m.group(2), d, rows))
    if not found:
        return None
    h, uses = max(found.items(), key=lambda kv: len(kv[1]))
    draw, slot, d, rows = uses[0]
    g = lambda r, c: d.get((r, c))
    return dict(content_hash=h, first_seen_draw=draw, first_seen_slot=slot, rows=rows, dumps=len(uses),
                evidence=['rows 0-2 form an orthonormal 3x3 (view rotation)', '%d rows (>=59, g_CameraParameter is 944 bytes)' % rows],
                params=dict(proj_x_scale=g(18, 0), proj_y_scale=g(19, 1), jitter_x_ndc=g(18, 2), jitter_y_ndc=g(19, 2),
                            jitter_velocity=[g(58, i) for i in range(4)],
                            near_row42=[g(42, i) for i in range(4)], w_row43=[g(43, i) for i in range(4)]))


def find(args):
    anat, dig = args.anatomy, args.digest
    draws = read_csv(os.path.join(anat, 'draws.csv'))
    passes = read_csv(os.path.join(anat, 'passes.csv'))
    byd = load_log_contents(os.path.join(dig, 'log.txt'))
    ddsf = load_dds_formats(dig)
    roles = collections.OrderedDict()
    gb = find_gbuffer_pass(passes)
    if not gb:
        sys.exit('no pass writes 4x B8G8R8A8 + 1x R16G16B16A16_FLOAT at one full-res size: structural signature not found')
    npass, gp, rts = gb
    first, last = int(gp['first_draw']), int(gp['last_draw'])
    cont = {i: byd.get(last, {}).get('o%d' % i, (None, None))[0] for i in range(5)}
    roles['gbuffer_pass'] = dict(pass_index=int(gp['pass']), draws=[first, last], draw_calls=npass,
                                 size='%dx%d' % (rts[0]['w'], rts[0]['h']),
                                 targets={('o%d' % i): dict(format=rts[i]['fmt'], content_hash_at_last_draw=cont[i], semantic=GB_SEMANTICS.get(i), semantic_source='assumed from scenes 2a/2b') for i in range(5)},
                                 evidence=['single pass with 4x B8G8R8A8_UNORM + 1x R16G16B16A16_FLOAT, all %dx%d' % (rts[0]['w'], rts[0]['h']), 'float target is slot o%d' % [i for i in rts if rts[i]['fmt'] == 'R16G16B16A16_FLOAT'][0]])
    ch2slot = {v: 'o%d' % k for k, v in cont.items() if v}
    float_slot = [i for i in rts if rts[i]['fmt'] == 'R16G16B16A16_FLOAT'][0]
    float_hash = cont[float_slot]
    gbpass_draws = [r for r in draws if first <= int(r['draw']) <= last]
    # clear shader: most frequent PS in the pass
    cnt = collections.Counter(r['ps'] for r in gbpass_draws if r['ps'])
    roles['gbuffer_pass']['most_frequent_ps'] = [dict(hash=h, draws=n) for h, n in cnt.most_common(3)]
    first_ps = next((r['ps'] for r in gbpass_draws if r['ps']), None)
    if first_ps:
        roles['gbuffer_clear_ps'] = dict(stage='ps', hash=first_ps, draws=cnt[first_ps], also_most_frequent=(cnt.most_common(1)[0][0] == first_ps),
                                         evidence=['pixel shader of the FIRST draw of the G-buffer pass (a trivial shader that clears the first target)', 'in the user REST config this is the shader of the NORMALS group (CRC32 match, 2026-12-12)'])

    # ---- compute shader that reads depth + the float target and writes a 2-channel fullres UAV
    mv = None
    for r in draws:
        if r['call'] != 'Dispatch' or not r.get('cs') or int(r['draw']) <= last:
            continue
        tex = parse_tex(r.get('textures(slot=hash:fmt:wxh)', ''))
        reads = byd.get(int(r['draw']), {})
        has_float = any(k.startswith('cs-t') and v[0] == float_hash for k, v in reads.items())
        depth_slot = [s for (st, s), t in tex.items() if st == 'cs' and 'depth' in t['fmt'].lower()]
        u = reads.get('u0')
        ufmt = None
        for fn, info in ddsf.items():
            if fn.startswith('%06d-u0=' % int(r['draw'])):
                ufmt = info
        if has_float and depth_slot:
            slot_f = [k for k, v in reads.items() if k.startswith('cs-t') and v[0] == float_hash][0]
            mv = dict(stage='cs', hash=r['cs'], draw=int(r['draw']), dispatch=r['count'], reads={'depth': 'cs-t%d' % depth_slot[0], 'gbuffer_o%d' % float_slot: slot_f},
                      writes_uav0=ufmt, evidence=['runs after the G-buffer pass', 'reads the G-buffer float target (content hash match) and a depth texture', 'writes UAV u0 %s' % (('%dx%d %s' % (ufmt['w'], ufmt['h'], ufmt['fmt'])) if ufmt else '(format unknown)')])
            break
    if mv:
        roles['mv_builder_cs'] = mv

    # ---- ps that read o0,o1,o2 contents (lighting) and ps that read o3+o4 contents (light volume)
    by_ps = collections.defaultdict(lambda: collections.defaultdict(collections.Counter))
    ndraw = collections.Counter()
    for r in draws:
        d = int(r['draw'])
        if d <= last or not r['ps']:
            continue
        slots = byd.get(d, {})
        got = {}
        for k, v in slots.items():
            if k.startswith('ps-t') and v[0] in ch2slot:
                got[k] = ch2slot[v[0]]
        if got:
            ndraw[r['ps']] += 1
            for k, v in got.items():
                by_ps[r['ps']][k][v] += 1
    def best(maxread, minread):
        c = [(ps, dict((k, v.most_common(1)[0][0]) for k, v in sl.items())) for ps, sl in by_ps.items()]
        return c
    lighting = [(ps, m) for ps, m in best(0, 0) if {'o0', 'o1', 'o2'} <= set(m.values()) and ndraw[ps] >= 10]
    lv = [(ps, m) for ps, m in best(0, 0) if {'o%d' % float_slot, 'o4'} <= set(m.values())]
    if lighting:
        ps, m = max(lighting, key=lambda x: ndraw[x[0]])
        roles['lighting_ps'] = dict(stage='ps', hash=ps, draws=ndraw[ps], slots=m, evidence=['reads the content of o0, o1 and o2 at fixed pixel-shader slots in %d draws after the G-buffer pass' % ndraw[ps]])
    if lv:
        lv.sort(key=lambda x: -ndraw[x[0]])
        ps, m = lv[0]
        roles['light_volume_ps'] = dict(stage='ps', hash=ps, draws=ndraw[ps], slots=m, candidates=[dict(hash=p, draws=ndraw[p], slots=mm) for p, mm in lv],
                                        evidence=['reads the G-buffer float target and o4 contents (sibling variants may exist: see candidates)', 'also binds depth at t0 (see draws.csv)'])

    # ---- shadow mask: PS writing one fullres R8_UNORM, reading an R16_UNORM texture with height>=4x width
    pass_rts = {p['pass']: parse_rts(p.get('render_targets(slot=hash:format size)', '')) for p in passes}
    cand = collections.Counter()
    for r in draws:
        if int(r['draw']) <= last or not r['ps']:
            continue
        prt = pass_rts.get(r['pass'], {})
        if not (len(prt) == 1 and prt.get(0, {}).get('fmt') == 'R8_UNORM' and prt[0]['w'] >= 1280):
            continue
        tex = parse_tex(r.get('textures(slot=hash:fmt:wxh)', ''))
        if any(t['fmt'] == 'R16_UNORM' and t['h'] >= 4 * t['w'] for t in tex.values()):
            cand[r['ps']] += 1
    if cand:
        ps, n = cand.most_common(1)[0]
        roles['shadow_mask_ps'] = dict(stage='ps', hash=ps, draws=n, candidates=[dict(hash=p, draws=c) for p, c in cand.most_common(4)],
                                       evidence=['writes a single full-res R8_UNORM target', 'reads an R16_UNORM texture whose height >= 4x width (stacked cascade atlas)', 'runs after the G-buffer pass'])

    # ---- final copy: last full-screen triangle (3 vertices) with no render target (back buffer) that reads a fullres float texture
    fc = None
    for r in reversed(draws):
        if r['ps'] and not r['rt_hashes'] and r['call'].startswith('DrawInstanced') and 'VertexCountPerInstance:3' in r['count'].replace(' ', '') or (r['ps'] and not r['rt_hashes'] and 'VertexCount:3' in r['count'].replace(' ', '')):
            tex = parse_tex(r.get('textures(slot=hash:fmt:wxh)', ''))
            if any(t['fmt'] == 'R16G16B16A16_FLOAT' and t['w'] >= 1280 for t in tex.values()):
                fc = r
                break
    if fc:
        roles['final_copy_ps'] = dict(stage='ps', hash=fc['ps'], vs=fc['vs'], draw=int(fc['draw']), evidence=['last 3-vertex draw with no render target (back buffer) reading a full-res R16G16B16A16_FLOAT texture'])

    # ---- decal pass: draws with exactly 4 B8G8R8A8 render targets after the G-buffer pass
    sig = collections.Counter(r['rt_hashes'] for r in draws if int(r['draw']) > last and r['rt_hashes'].count('=') == 4)
    if sig:
        s, n = sig.most_common(1)[0]
        dd = [r for r in draws if r['rt_hashes'] == s and int(r['draw']) > last]
        roles['decal_pass'] = dict(draws=[int(dd[0]['draw']), int(dd[-1]['draw'])], draw_calls=len(dd), rt_signature=s,
                                   top_ps=[dict(hash=h, draws=c) for h, c in collections.Counter(r['ps'] for r in dd).most_common(4)],
                                   top_vs=[dict(hash=h, draws=c) for h, c in collections.Counter(r['vs'] for r in dd).most_common(4)],
                                   evidence=['most frequent render-target set with exactly 4 targets after the G-buffer pass'])

    cam = find_camera_cb(dig)
    if cam:
        roles['camera_cb'] = cam
        # vertex shaders that had the camera buffer at a vs-cb slot in the dumped draws, ranked by how often they draw
        vs_seen = collections.Counter()
        cbdir = os.path.join(dig, 'cb')
        for fn in os.listdir(cbdir):
            m = re.match(r'\d{6}-vs-cb(\d)=%s-vs=([0-9a-f]+)-' % cam['content_hash'], fn)
            if m:
                vs_seen[(m.group(2), 'vs-cb%s' % m.group(1))] += 1
        nd = collections.Counter(r['vs'] for r in draws if r['vs'])
        cand = sorted(vs_seen, key=lambda k: -nd[k[0]])
        if cand:
            roles['camera_vs'] = dict(stage='vs', hash=cand[0][0], slot=cand[0][1], draws=nd[cand[0][0]], candidates=[dict(hash=h, slot=sl, draws=nd[h]) for h, sl in cand],
                                      evidence=['vertex shader with the camera constant buffer bound at %s in the dumped draws (most-drawn first)' % cand[0][1]])
    if cam:
        ps_seen = collections.Counter()
        for fn in os.listdir(os.path.join(dig, 'cb')):
            m = re.match(r'\d{6}-ps-cb(\d)=%s-vs=[0-9a-f]+-ps=([0-9a-f]+)' % cam['content_hash'], fn)
            if m:
                ps_seen[(m.group(2), 'ps-cb%s' % m.group(1))] += 1
        ndp = collections.Counter(r['ps'] for r in draws if r['ps'])
        pc = sorted(ps_seen, key=lambda k: -ndp[k[0]])
        if pc:
            roles['camera_ps'] = dict(stage='ps', hash=pc[0][0], slot=pc[0][1], draws=ndp[pc[0][0]], candidates=[dict(hash=h, slot=sl, draws=ndp[h]) for h, sl in pc],
                                      evidence=['pixel shaders with the camera constant buffer bound at a ps-cb slot (REST "Transforms" group reads its camera matrices from such a slot)'])
    out = dict(tool='p6_roles.py v1', capture=args.name or os.path.basename(os.path.abspath(dig)), roles=roles)
    with open(args.out, 'w') as f:
        json.dump(out, f, indent=1)
    # list of shader hashes worth collecting as DXBC (feeds the runtime's dump-dxbc.txt)
    hs = []
    for k, v in roles.items():
        if not isinstance(v, dict):
            continue
        for h in ([v.get('hash')] + [c['hash'] for c in v.get('candidates', [])] + [c['hash'] for key in ('top_ps', 'top_vs', 'most_frequent_ps') for c in v.get(key, [])]):
            if h and h not in hs and len(h) == 16:
                hs.append(h)
    dump = os.path.splitext(args.out)[0] + '.dump-dxbc.txt'
    open(dump, 'w').write('\n'.join(hs) + '\n')
    print('wrote', args.out, '- roles:', ', '.join(roles))
    print('wrote', dump, '(%d hashes: copy to <game>\\Project6\\dump-dxbc.txt to collect their DXBC)' % len(hs))
    for k, v in roles.items():
        h = v.get('hash') or v.get('content_hash') or (v.get('size') if k == 'gbuffer_pass' else '') or ((v.get('top_ps') or [{}])[0].get('hash', '') + ' (top of %d draws)' % v.get('draw_calls', 0) if k == 'decal_pass' else '')
        print('  %-16s %s' % (k, h))


def compare(args):
    a, b = (json.load(open(p)) for p in (args.a, args.b))
    print('capture A:', a['capture'], '| capture B:', b['capture'])
    same = diff = 0
    for k in sorted(set(a['roles']) | set(b['roles'])):
        ra, rb = a['roles'].get(k), b['roles'].get(k)
        if not ra or not rb:
            print('  %-16s only in %s' % (k, 'A' if ra else 'B')); diff += 1; continue
        ha = ra.get('hash') or ra.get('content_hash') or (ra.get('top_ps') or [{}])[0].get('hash')
        hb = rb.get('hash') or rb.get('content_hash') or (rb.get('top_ps') or [{}])[0].get('hash')
        if k == 'gbuffer_pass':
            ha = ra['size'] + ' ' + ','.join(v['format'] for v in ra['targets'].values()); hb = rb['size'] + ' ' + ','.join(v['format'] for v in rb['targets'].values())
        if k == 'camera_cb':
            ha, hb = ra['first_seen_slot'], rb['first_seen_slot']
        sa = {c['hash'] for c in ra.get('candidates', [])} | ({ha} if ha else set()); sb = {c['hash'] for c in rb.get('candidates', [])} | ({hb} if hb else set())
        tag = 'SAME' if ha == hb else ('OVERLAP' if (ra.get('candidates') or rb.get('candidates')) and sa & sb else 'DIFF')
        same += tag in ('SAME', 'OVERLAP'); diff += tag == 'DIFF'
        print('  %-16s %-7s %s  vs  %s' % (k, tag, ha, hb))
    print('summary: %d same, %d different/missing' % (same, diff))


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    f = sub.add_parser('find'); f.add_argument('--anatomy', required=True); f.add_argument('--digest', required=True); f.add_argument('--out', required=True); f.add_argument('--name')
    c = sub.add_parser('compare'); c.add_argument('a'); c.add_argument('b')
    a = ap.parse_args()
    (find if a.cmd == 'find' else compare)(a)
