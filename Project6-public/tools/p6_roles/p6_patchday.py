#!/usr/bin/env python3
"""p6_patchday.py - one command after a game patch: capture digest in, report + regenerated files out.

  python p6_patchday.py --digest <digest folder or digest.zip> --out <work folder> [--baseline roles.json]
                        [--crc-table table.csv --rest-ini <your REST ini>]

What it does (all offline, nothing touches the game):
  1. frame_anatomy on the digest                         -> <out>/anatomy/
  2. p6_roles find (structure only, no hashes assumed)   -> <out>/roles.json and roles.dump-dxbc.txt
  3. compare with the baseline roles (default: the 2026-12-08 scene 2a roles in samples/) -> which roles moved
  4. regenerate the viewer ini from the new roles        -> <out>/p6_normals_diag.ini
  5. optional: with --crc-table (CRC32 of freshly collected DXBC) and --rest-ini: rewrite the REST hashes -> <out>/<ini name>.new.ini
  6. write <out>/PATCHDAY-REPORT.md with the result and the exact next steps.
See PATCHDAY.md for the whole routine. Digest = output of capture_digest.py (log.txt, fa_tree.json, dds_headers.json, jpg_dims.json, cb/)."""
import os, sys, json, argparse, subprocess, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
PY = sys.executable


def run(cmd, must=True):
    print('>', ' '.join('"%s"' % c if ' ' in c else c for c in cmd))
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.stdout.strip():
        print(r.stdout.rstrip())
    if r.returncode and must:
        print(r.stderr.rstrip()); sys.exit('step failed (exit %d)' % r.returncode)
    return r


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--digest', required=True); ap.add_argument('--out', required=True)
    ap.add_argument('--baseline', default=os.path.join(HERE, 'samples', 'roles_scene2a.json'))
    ap.add_argument('--template', default=os.path.join(HERE, '..', 'normals_diag', 'p6_normals_diag.ini.template'))
    ap.add_argument('--crc-table'); ap.add_argument('--rest-ini'); ap.add_argument('--name')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    dig = a.digest
    if dig.lower().endswith('.zip'):
        dig2 = os.path.join(a.out, 'digest'); os.makedirs(dig2, exist_ok=True)
        zipfile.ZipFile(dig).extractall(dig2); dig = dig2
    for need in ('log.txt', 'fa_tree.json', 'dds_headers.json', 'jpg_dims.json'):
        if not os.path.exists(os.path.join(dig, need)):
            sys.exit('digest folder lacks %s (make it with capture_digest.py)' % need)
    anat = os.path.join(a.out, 'anatomy')
    fa = os.path.join(HERE, '..', 'frame_anatomy', 'frame_anatomy.py')
    run([PY, fa, '--tree', os.path.join(dig, 'fa_tree.json'), '--log', os.path.join(dig, 'log.txt'), '--dds', os.path.join(dig, 'dds_headers.json'),
         '--jpgdims', os.path.join(dig, 'jpg_dims.json'), '--out', anat])
    roles = os.path.join(a.out, 'roles.json')
    r = run([PY, os.path.join(HERE, 'p6_roles.py'), 'find', '--anatomy', anat, '--digest', dig, '--out', roles, '--name', a.name or os.path.basename(os.path.abspath(a.out))], must=False)
    if r.returncode:
        open(os.path.join(a.out, 'PATCHDAY-REPORT.md'), 'w').write('# Patch-day report\n\nSTRUCTURE NOT FOUND: p6_roles could not find the G-buffer pass signature (4x B8G8R8A8 + 1x R16G16B16A16_FLOAT at one full-res size).\nThis means the engine changed its G-buffer layout. Capture was analysed in %s; look at anatomy/report.md and passes.csv.\n\n```\n%s\n```\n' % (anat, (r.stdout + r.stderr).strip()))
        sys.exit('G-buffer signature not found - see PATCHDAY-REPORT.md')
    cmp = run([PY, os.path.join(HERE, 'p6_roles.py'), 'compare', a.baseline, roles])
    gen = run([PY, os.path.join(HERE, 'p6_gen_viewer.py'), '--roles', roles, '--template', a.template, '--out', os.path.join(a.out, 'p6_normals_diag.ini')], must=False)
    rest_out = None
    if a.crc_table and a.rest_ini:
        rest_out = os.path.join(a.out, os.path.basename(a.rest_ini) + '.new.ini')
        e = run([PY, os.path.join(HERE, 'p6_rest.py'), 'emit', '--ini', a.rest_ini, '--table', a.crc_table, '--roles', roles, '--out', rest_out], must=False)
        rest_txt = e.stdout
    else:
        rest_txt = '(skipped: needs --crc-table from freshly collected DXBC and --rest-ini)'
    # ---- report
    R = json.load(open(roles))['roles']; B = json.load(open(a.baseline))['roles']
    moved = [l for l in cmp.stdout.splitlines() if ' DIFF ' in l or 'only in' in l]
    lines = ['# Patch-day report', '', 'capture: `%s`   baseline: `%s`' % (a.digest, os.path.basename(a.baseline)), '', '## Roles found by structure', '']
    lines += ['| role | hash | baseline hash |', '|---|---|---|']
    for k, v in R.items():
        h = v.get('hash') or v.get('content_hash') or ((v.get('top_ps') or [{}])[0].get('hash')) or v.get('size', '')
        bh = (B.get(k) or {}).get('hash') or (B.get(k) or {}).get('content_hash') or (((B.get(k) or {}).get('top_ps') or [{}])[0].get('hash')) or (B.get(k) or {}).get('size', '-')
        lines.append('| %s | %s | %s |' % (k, h, bh))
    lines += ['', '## Comparison with baseline', '', '```', cmp.stdout.strip(), '```', '']
    lines += ['## Verdict', '']
    tags = [l.split()[1] for l in cmp.stdout.splitlines() if l.startswith('  ') and len(l.split()) > 1]
    overlap = [l.split()[0] for l in cmp.stdout.splitlines() if ' OVERLAP ' in l]
    if not moved:
        lines.append('All %d roles were found again: %d SAME, %d OVERLAP, 0 different or missing.' % (len(tags), tags.count('SAME'), len(overlap)))
        if overlap:
            lines.append('OVERLAP (%s): a different shader came out on top, but the two candidate lists share one. Do not treat its hash as fixed.' % ', '.join(overlap))
        lines.append('This compares roles between two captures. It does NOT show that shader hashes survived a patch; use compare_catalogues.py for that.')
    else:
        lines.append('These roles DIFFER from the baseline (shader hashes moved or roles vanished). Treat every hard-coded hash for them as stale:')
        lines += ['', '```'] + moved + ['```']
    lines += ['', '## Generated files', '', '- `roles.json` / `roles.dump-dxbc.txt` (hashes to collect as DXBC)', '- `p6_normals_diag.ini` (viewer ini from the new roles; %s)' % ('OK' if not gen.returncode else 'PROBLEMS: ' + gen.stdout.strip().replace('\n', ' '))]
    if rest_out:
        lines += ['- `%s`' % os.path.basename(rest_out), '', '```', rest_txt.strip(), '```']
    else:
        lines += ['', '## REST', '', rest_txt]
    lines += ['', '## Next steps', '',
              '1. Copy `roles.dump-dxbc.txt` to `<game>\\Project6\\dump-dxbc.txt`, launch the game to the title screen, quit; copy `<game>\\Project6\\shader-dxbc\\*.bin` to a folder.',
              '2. `python p6_rest.py crc-table --bins <that folder> --out table.csv`',
              '3. Re-run this script with `--crc-table table.csv --rest-ini <your REST ini>` to get the updated REST hashes (Motion vectors, Normals, Decal Normals).',
              '4. Copy `p6_normals_diag.ini` over `files/normals_diag/p6_normals_diag.ini`, then `python p6_diag.py enable --game <game>` and check F11 views.']
    open(os.path.join(a.out, 'PATCHDAY-REPORT.md'), 'w').write('\n'.join(lines) + '\n')
    print('\nwrote', os.path.join(a.out, 'PATCHDAY-REPORT.md'))


if __name__ == '__main__':
    main()
