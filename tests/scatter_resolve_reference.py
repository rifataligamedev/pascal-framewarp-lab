"""CPU reference tests for the experimental two-pass depth-prioritized warp."""
import struct

W, H = 256, 8
UNCOVERED = 0xFFFFFFFF
KEY_MAX = 0xFFFFFF00
KEY_SCALE = 4294967040.0

def f32(v):
    return struct.unpack("<f", struct.pack("<f", v))[0]

def encode_depth(d, reversed_z=False):
    q = int(f32(f32(d) * f32(KEY_SCALE)))
    return KEY_MAX - q if reversed_z else q

def decode_depth(k, reversed_z=False):
    q = KEY_MAX - k if reversed_z else k
    return f32(q / KEY_SCALE)

def identity():
    return (1.,0.,0.,0., 0.,1.,0.,0., 0.,0.,1.,0., 0.,0.,0.,1.)

def transform(v, m):
    return tuple(sum(v[r] * m[r*4+c] for r in range(4)) for c in range(4))

def pixel_ndc(x, y):
    return ((x + .5) * 2 / W - 1, 1 - (y + .5) * 2 / H)

def ndc_pixel(x, y):
    if not (-1 <= x < 1 and -1 <= y < 1):
        return None
    return (min(int((x*.5+.5)*W), W-1),
            min(int((.5-y*.5)*H), H-1))

def run(depths, forward, inverse, reversed_z=False):
    keys = [UNCOVERED] * (W*H)
    for y in range(H):
        for x in range(W):
            z = depths[y*W+x]
            tx, ty, tz, tw = transform((*pixel_ndc(x,y), z, 1), forward)
            if tw <= 1e-6:
                continue
            tx, ty, tz = tx/tw, ty/tw, tz/tw
            if not (0 <= tz <= 1):
                continue
            p = ndc_pixel(tx, ty)
            if p is None:
                continue
            i = p[1]*W+p[0]
            keys[i] = min(keys[i], encode_depth(tz, reversed_z))
    src = [None] * (W*H)
    for y in range(H):
        for x in range(W):
            i = y*W+x
            if keys[i] == UNCOVERED:
                continue
            z = decode_depth(keys[i], reversed_z)
            sx, sy, _, sw = transform((*pixel_ndc(x,y), z, 1), inverse)
            if abs(sw) <= 1e-6:
                continue
            p = ndc_pixel(sx/sw, sy/sw)
            if p is not None:
                src[i] = p[1]*W+p[0]
    return src

def test_identity_both_depth_modes():
    for rz, depth in ((False,.35),(True,.75)):
        assert run([depth]*(W*H), identity(), identity(), rz) == list(range(W*H))

def test_translation_holes():
    f, inv = list(identity()), list(identity())
    f[12], inv[12] = -.10, .10
    got = run([.5]*(W*H), tuple(f), tuple(inv))
    assert 0 < sum(p is not None for p in got) < W*H
    assert got[W-1] is None

def test_near_surface_wins_standard_z():
    f, inv = list(identity()), list(identity())
    f[8], inv[8] = .5, -.5
    d = [1.]*(W*H)
    y = H//2
    d[y*W+100], d[y*W+132] = .5, 0.
    got = run(d, tuple(f), tuple(inv))
    assert got[y*W+132] == y*W+132

def test_near_surface_wins_reversed_z():
    f, inv = list(identity()), list(identity())
    f[8], inv[8] = .5, -.5
    d = [0.]*(W*H)
    y = H//2
    d[y*W+100], d[y*W+164] = 1., 0.
    got = run(d, tuple(f), tuple(inv), True)
    assert got[y*W+164] == y*W+100

if __name__ == "__main__":
    tests = (test_identity_both_depth_modes, test_translation_holes,
             test_near_surface_wins_standard_z, test_near_surface_wins_reversed_z)
    for test in tests:
        test()
        print("PASS:", test.__name__)
    print("PASS:", len(tests), "scatter/resolve reference tests")
