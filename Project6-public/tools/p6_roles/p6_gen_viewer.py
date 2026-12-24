#!/usr/bin/env python3
"""p6_gen_viewer.py - write the viewer ini (files/normals_diag/p6_normals_diag.ini) from its template and roles found by p6_roles.py.

  python p6_gen_viewer.py --roles roles_2a.json [--roles roles_2b.json] --template p6_normals_diag.ini.template --out p6_normals_diag.ini

Several --roles files are merged (union of hashes), which is what you want when a shader has sibling variants per scene.
The slot numbers in each hook come from the roles' own evidence (which pixel-shader slot held which G-buffer target)."""
import json, argparse, sys


def load(paths):
    return [json.load(open(p))['roles'] for p in paths]


def uniq(seq):
    out = []
    for x in seq:
        if x not in out:
            out.append(x)
    return out


def slot_of(slots, target):
    for k, v in slots.items():
        if v == target:
            return k
    return None


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--roles', action='append', required=True); ap.add_argument('--template', required=True); ap.add_argument('--out', required=True)
    a = ap.parse_args()
    R = load(a.roles)
    problems = []
    # lighting
    light = uniq([(r['lighting_ps']['hash'], r['lighting_ps']['slots']) for r in R if 'lighting_ps' in r], )
    seen, blocks = set(), []
    for h, sl in light:
        if h in seen: continue
        seen.add(h)
        t0, t1, t2 = slot_of(sl, 'o0'), slot_of(sl, 'o1'), slot_of(sl, 'o2')
        if not (t0 and t1 and t2): problems.append('lighting_ps %s lacks o0/o1/o2 slots' % h); continue
        blocks.append('[ShaderOverrideP6Lighting%d]\nhash = %s\nResourceP6N0 = reference %s\nResourceP6Mat = reference %s\nResourceP6Alb = reference %s\n' % (len(blocks), h, t0, t1, t2))
    L = '\n'.join(blocks) or '; (no lighting_ps role found)'
    # light volume
    seen, blocks = set(), []
    for r in R:
        for c in (r.get('light_volume_ps') or {}).get('candidates', []):
            if c['draws'] < 4 or c['hash'] in seen: continue
            t3, t4 = slot_of(c['slots'], 'o3'), slot_of(c['slots'], 'o4')
            if not (t3 and t4): continue
            seen.add(c['hash'])
            blocks.append('[ShaderOverrideP6LightVolume%d]\nhash = %s\nif $view != 0\n\tif $n == 0\n\t\tResourceP6N4 = copy %s\n\t\tResourceP6MV = copy %s\n\tendif\n\tif $n == 4\n\t\tResourceP6MV2 = copy %s\n\tendif\n\t$n = $n + 1\nendif\n' % (len(blocks), c['hash'], t4, t3, t3))
    LV = '\n'.join(blocks)
    if not blocks: problems.append('no light_volume_ps candidates with >=4 draws and o3/o4 slots')
    # camera vs
    seen, blocks = set(), []
    for r in R:
        for c in (r.get('camera_vs') or {}).get('candidates', []):
            if c['slot'] != 'vs-cb0' or c['draws'] < 20 or c['hash'] in seen: continue
            seen.add(c['hash'])
            blocks.append('[ShaderOverrideP6CameraVS%d]\nhash = %s\nResourceP6Cam = reference vs-cb0\n' % (len(blocks), c['hash']))
    CAM = '\n'.join(blocks[:3])
    if not blocks: problems.append('no camera_vs candidate at vs-cb0 with >=20 draws')
    # motion-vector compute shader
    seen, blocks = set(), []
    for r in R:
        m = r.get('mv_builder_cs')
        if not m or m['hash'] in seen: continue
        seen.add(m['hash'])
        depth = m['reads'].get('depth', 'cs-t0')
        blocks.append('[ShaderOverrideP6MVBuilder%d]\nhash = %s\nResourceP6MVFull = reference cs-u0\nResourceP6Depth = reference %s\n' % (len(blocks), m['hash'], depth))
    MV = '\n'.join(blocks) or '; (no mv_builder_cs role found)'
    if not blocks: problems.append('no mv_builder_cs role')
    t = open(a.template).read()
    for k, v in (('{{LIGHTING_BLOCKS}}', L), ('{{LIGHT_VOLUME_BLOCKS}}', LV), ('{{CAMERA_BLOCKS}}', CAM), ('{{MV_BLOCKS}}', MV)):
        t = t.replace(k, v.rstrip('\n'))
    open(a.out, 'w').write(t)
    print('wrote', a.out)
    for p in problems:
        print('PROBLEM:', p)
    sys.exit(1 if problems else 0)


if __name__ == '__main__':
    main()
