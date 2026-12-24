#!/usr/bin/env python3
"""Tests for p6_gen_tint.py and the tint maths. python test_p6_mod.py"""
import json, os, tempfile
import p6_gen_tint as g


def roles(d):
    f = tempfile.NamedTemporaryFile('w', suffix='.json', delete=False)
    json.dump({'roles': d}, f)
    f.close()
    return f.name


a = roles({'final_copy_ps': {'hash': '0123456789abcdef'}})
assert g.hashes([a, a]) == ['0123456789abcdef']
assert '[ShaderOverrideP6Tint0]' in g.build(g.hashes([a]))
assert '[ShaderOverride' not in g.build(g.hashes([roles({})]))

L, H = (0.2126, 0.7152, 0.0722), (1.9, 0.55, 1.6)
dot = lambda x, y: sum(i * j for i, j in zip(x, y))
tint = lambda c: [dot(c, L) * h / dot(H, L) for h in H]
once = tint((0.2, 0.7, 0.4))
assert all(abs(x - y) < 1e-9 for x, y in zip(once, tint(once)))
import p6_gen_hair as hr
b = roles({'decal_pass': {'top_ps': [{'hash': 'a' * 16}]}, 'lighting_ps': {'hash': 'b' * 16}})
ini = hr.build(*hr.hashes([b, b]))
assert ini.count('[ShaderOverride') == 2
assert '[ShaderOverride' not in hr.build(*hr.hashes([roles({})]))
import p6_gen_ao as ao
c = roles({'decal_pass': {'top_ps': [{'hash': 'a' * 16}]}, 'lighting_ps': {'hash': 'b' * 16, 'slots': {'ps-t5': 'o0'}},
           'mv_builder_cs': {'hash': 'd' * 16, 'reads': {'depth': 'cs-t0'}},
           'camera_vs': {'candidates': [{'hash': 'c' * 16, 'slot': 'vs-cb0', 'draws': 99}]}})
ini = ao.build(*ao.found([c]))
assert ini.count('[ShaderOverride') == 4 and 'copy ps-t5' in ini and 'copy cs-t0' in ini and 'copy oD' not in ini
assert '[ShaderOverride' not in ao.build(*ao.found([roles({})]))

# position reconstruction and view-matrix convention, against the camera constants captured in scene2b
rows = [(0.092693232, -9.31322908e-10, 0.995694876), (0.0596471429, 0.998204231, -0.00555279152),
        (-0.993906677, 0.0599050485, 0.0925267562)]
px, py, jx, jy, near = 1.36843026, 2.43276501, 0.000209083577, 3.65162414e-05, 0.1
V = (0.7, -1.2, -5.0)                                   # a view-space point
w = -V[2]
ndc = ((px * V[0] + jx * V[2]) / w, (py * V[1] + jy * V[2]) / w)
z = near / (near / w)
back = ((ndc[0] + jx) * z / px, (ndc[1] + jy) * z / py, -z)
assert all(abs(x - y) < 1e-9 for x, y in zip(back, V))
assert dot(rows[1], (0, 1, 0)) > 0.99                   # world up stays view up
import p6_find_ao as fa, p6_gen_gao as gg
def log(extra_write=False):
    L = []
    def d(n, ps, rt, srv):
        L.append('%06d PSSetShader(x) hash=%s' % (n, ps))
        L.append('%06d OMSetRenderTargets(x)' % n)
        L.extend('       %d: view=0 resource=0 hash=%s' % (i, h) for i, h in enumerate(rt))
        for slot, h in srv:
            L.append('%06d PSSetShaderResources(StartSlot:%d, NumViews:1, x)' % (n, slot))
            L.append('       %d: view=0 resource=0 hash=%s' % (slot, h))
        L.append('%06d Draw(3)' % n)
    d(1, 'aa', ['a0a0'], [])
    if extra_write:
        d(2, 'aa', ['a0a0'], [])
    d(10, 'e' * 16, ['cccc'], [(1, 'a0a0')])
    d(20, 'b' * 16, ['cccc'], [(1, 'ffff'), (10, 'a0a0')])
    return '\n'.join(L)
R = {'lighting_ps': {'hash': 'b' * 16, 'slots': {'ps-t5': 'o0'}}, 'decal_pass': {'draws': [5, 8]},
     'light_volume_ps': {'candidates': [{'hash': 'e' * 16, 'slots': {'ps-t3': 'o0'}}]}}
hooks = fa.find(log(), R)
assert hooks == [{'hash': 'e' * 16, 'ao': 'ps-t1', 'normal': 'ps-t3'}, {'hash': 'b' * 16, 'ao': 'ps-t10', 'normal': 'ps-t5'}]
assert fa.find(log(extra_write=True), R) == []
ini = gg.build(['a' * 16], ['c' * 16], {'d' * 16: 'cs-t0'}, hooks)
assert ini.count('[ShaderOverride') == 5 and 'ps-t10 = ResourceP6GOut' in ini
# the game's AO texture must never become a render target
assert 'o0 = set_viewport ResourceP6GTarget' not in ini and 'ps-t10 = null' not in ini
assert '[ShaderOverride' not in gg.build(['a' * 16], ['c' * 16], {'d' * 16: 'cs-t0'}, [])
print('PASS')
