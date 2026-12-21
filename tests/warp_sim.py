"""Offline test of the 'keep a depth range sharp' warp for moving-camera photos: layered scene, 25 lens points.
Prints errors against the ideal picture (range perfectly sharp, background blurred) and saves warp_sim.png"""
import numpy as np, cv2, time, sys
CHECK = int(sys.argv[1]) if len(sys.argv) > 1 else 1; cv2.setNumThreads(4)
H, W = 300, 560; SS = 3; rng = np.random.default_rng(1); F = 2.62; S = .10; BINF = 75.0        # px at infinity (4K scale)
# layers: (depth map function, colour, alpha) at 3x supersampling
def blank(): return np.zeros((H*SS, W*SS, 3), np.float32), np.zeros((H*SS, W*SS), np.float32)
def strands(n, x0, x1, th, col, seed):
    r = np.random.default_rng(seed); a = np.zeros((H*SS, W*SS), np.uint8)
    for _ in range(n):
        x = r.uniform(x0, x1) * SS; pts = np.array([[x + r.uniform(-14, 14)*SS*np.sin(t*3 + x), t*H*SS] for t in np.linspace(.05, .95, 24)]); cv2.polylines(a, [np.int32(pts*16)], False, 255, int(max(1, round(th*SS))), cv2.LINE_AA, 4)
    return np.ones((H*SS, W*SS, 3), np.float32)*np.float32(col), a.astype(np.float32)/255
L = []
bg = cv2.GaussianBlur(rng.random((H*SS, W*SS, 3)).astype(np.float32), (0, 0), 6*SS); bg = (bg - bg.min())/(bg.max()-bg.min())*.25; 
for _ in range(14): cv2.circle(bg, (int(rng.uniform(0, W*SS)), int(rng.uniform(0, H*SS))), 4*SS, tuple(map(float, rng.uniform(.5, 4, 3))), -1)
L.append((8., bg, np.ones((H*SS, W*SS), np.float32)))
face, fa = blank(); cv2.ellipse(fa, (200*SS, 150*SS), (110*SS, 130*SS), 0, 0, 360, 1, -1); yy, xx = np.mgrid[:H*SS, :W*SS]; tex = .35 + .12*np.sign(np.sin(xx/SS*.9)*np.sin(yy/SS*.9)); face[:] = np.stack([tex*.8, tex*.9, tex], 2)
L.append(('slant', face, fa))                                                 # depth 2.55 .. 2.80 from left to right
L.append((2.70, *strands(30, 300, 420, 1.6, (.05, .06, .1), 2))); L.append((2.62, *strands(16, 260, 460, 1.2, (.2, .25, .5), 3)))
dn = lambda a: cv2.resize(a, (W, H), interpolation=cv2.INTER_AREA)
c_of = lambda z: 1 - F/z
def depth_of(l, x): return np.full_like(x, l) if l != 'slant' else 2.55 + .25*np.clip((x/SS - 90)/220, 0, 1)
def h(c, s): return np.where(c > s, (c - s)/(1 - s), np.where(c < -s, c + s, 0))
def shot(sh, disp):          # sh = lens shift in px at infinity; disp(c) = displacement factor
    col = np.zeros((H*SS, W*SS, 3), np.float32); zb = np.full((H*SS, W*SS), 100., np.float32); X, Y = np.float32(xx), np.float32(yy)
    for z, t, a in L:
        zz = depth_of(z, X); d = np.float32(disp(c_of(zz)))*SS; mx, my = X - d*sh[0], Y - d*sh[1]
        if z == 'slant': zz = np.float32(depth_of(z, mx)); d = np.float32(disp(c_of(zz)))*SS; mx, my = X - d*sh[0], Y - d*sh[1]
        mx, my = np.float32(mx), np.float32(my); tt = cv2.remap(t, mx, my, cv2.INTER_LINEAR, borderMode=cv2.BORDER_REFLECT); aa = cv2.remap(a, mx, my, cv2.INTER_LINEAR); col = col*(1-aa[..., None]) + tt*aa[..., None]; zb = np.where(aa > .5, np.float32(zz), zb)
    return dn(col), zb[SS//2::SS, SS//2::SS]
def warp(col, z, sh, s, half=False):
    z = cv2.erode(z, np.ones((3, 3), np.uint8)) if CHECK >= 2 else z
    ln = s*np.hypot(*sh); n = max(1, int(np.ceil(ln/.5))); step = s/n; X, Y = np.meshgrid(np.arange(W, dtype=np.float32), np.arange(H, dtype=np.float32))
    bz = np.full((H, W), 1e9, np.float32); bt = np.zeros((H, W), np.float32); fz = np.full((H, W), -1., np.float32); ft = np.zeros((H, W), np.float32)
    for i in range(-n, n+1):
        t = i*step; zi = cv2.remap(z, np.float32(X + t*sh[0]), np.float32(Y + t*sh[1]), cv2.INTER_NEAREST, borderMode=cv2.BORDER_REPLICATE); c = c_of(zi); D = np.float32(c - h(c, s))
        ok = (abs(D - t)*np.hypot(*sh) <= .75) & (zi < bz)
        if CHECK: zp = cv2.remap(z, np.float32(X + D*sh[0]), np.float32(Y + D*sh[1]), cv2.INTER_NEAREST, borderMode=cv2.BORDER_REPLICATE); ok &= abs(c_of(zp) - c) * np.hypot(*sh) < 1.0
        bz[ok] = zi[ok]; bt[ok] = D[ok]; f = zi > fz; fz[f] = zi[f]; ft[f] = D[f]
    t = np.where(bz < 1e8, bt, ft); hole = (bz > 1e8).mean(); return cv2.remap(col, np.float32(X + t*sh[0]), np.float32(Y + t*sh[1]), cv2.INTER_CUBIC, borderMode=cv2.BORDER_REFLECT), hole
pts = [(np.sqrt((j+.5)/25)*np.cos(j*2.39996)*BINF, np.sqrt((j+.5)/25)*np.sin(j*2.39996)*BINF) for j in range(25)]
t0 = time.time(); lens, kept, ideal, holes = 0, 0, 0, []
for p in pts:
    c, z = shot(p, lambda c: c); lens = lens + c/25; w, ho = warp(c, z, p, S); kept = kept + w/25; holes.append(ho); ideal = ideal + shot(p, lambda c: h(c, S))[0]/25
if 'shader' in sys.argv:                      # the same frames through the real shader
    import subprocess
    with open('build/zone_in.bin', 'wb') as f:
        f.write(np.int32([W, H, 25]).tobytes() + np.float32([F, S]).tobytes())
        for p in pts: c, z = shot(p, lambda c: c); f.write(np.float32([p[0]/W, p[1]/H]).tobytes() + np.float32(1/z).tobytes() + np.float32(np.dstack([c, np.ones((H, W))])).tobytes())
    print(subprocess.run([__import__('os').path.abspath('build/zone.exe'), 'src/shaders/PhotoBokeh.hlsl', 'build/zone_in.bin', 'build/zone_out.bin'], capture_output=True, text=True).stdout.strip()[-300:])
    kept = np.fromfile('build/zone_out.bin', np.float32).reshape(25, H, W, 4)[..., :3].mean(0); print('SHADER result:')
sharp = shot((0, 0), lambda c: c)[0]
m = dict(face=np.s_[60:240, 110:270], strands=np.s_[20:280, 300:430], face_edge=np.s_[90:210, 290:325], background=np.s_[20:280, 480:550])
lap = lambda i: cv2.Laplacian(np.clip(i, 0, 1).mean(2), cv2.CV_32F)
for n, q in m.items(): print('%-10s' % n, 'error x1000: lens %.1f, kept %.1f | crispness: ideal %.1f lens %.1f kept %.1f' % (1e3*np.sqrt(((lens-ideal)[q]**2).mean()), 1e3*np.sqrt(((kept-ideal)[q]**2).mean()), *(1e3*lap(i)[q].std() for i in (ideal, lens, kept))))

print('no-match pixels %.2f %%, %.0f s' % (100*np.mean(holes), time.time() - t0))
g = lambda i: np.uint8(255*np.clip(i[10:290, 200:520], 0, 1)**(1/2.2)); cv2.imwrite(f'build/warp_sim{CHECK}.png', cv2.resize(np.hstack([g(sharp), g(lens), g(kept), g(ideal)]), None, fx=1.5, fy=1.5, interpolation=cv2.INTER_NEAREST))
