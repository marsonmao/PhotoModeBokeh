import numpy as np, sys
W, H = 960, 640; D = sys.argv[1]; bad = 0
R = lambda n: np.fromfile(f'{D}/{n}.f32.light', np.float32).reshape(H, W, 3) * 255
def check(ok, t):
    global bad; bad += not ok; print('ok   ' if ok else 'FAIL ', t)
yy, xx = np.mgrid[:H, :W]; d = np.hypot(xx - 130, yy - 200)
for name, live, photo in (('dim', 'fg_live', 'fg_light'), ('bright', 'fg_live10', 'fg_light10')):
    a, b = R(live), R(photo); c, r = d < 30, (d > 45) & (d < 55)
    dc, dr = [abs(b[m].mean(0) - a[m].mean(0)).max() for m in (c, r)]
    check(dc < 4 and dr < 8 and b[c][:, 0].std() < 4, f'{name} light disc: centre off by {dc:.1f} of 255, rim {dr:.1f}, unevenness {b[c][:, 0].std():.1f} (live {a[c][:, 0].std():.1f})')
a, b = R('fg_live'), R('fg_light'); e = b[60:200, 260:920] - a[60:200, 260:920]
check(np.sqrt((e ** 2).mean()) < 5 and abs(e.mean()) < 2, f'large lights behind an object: off by {np.sqrt((e ** 2).mean()):.1f} rms (v1.2.5: 11.7), mean {e.mean():+.1f}')
a, b = R('fg_rough_live'), R('fg_rough'); e = b[10:200] - a[10:200]
check(np.sqrt((e ** 2).mean()) < 12 and abs(e.mean()) < 3, f'Solid discs off, lights far behind: photo off by {np.sqrt((e ** 2).mean()):.1f} rms, mean {e.mean():+.1f} (v1.3.1: black)')
a, b = R('fg_near_live')[..., 0], R('fg_near')[..., 0]; la, lb = (np.maximum(q[150:250, 80:180] - 48, 0).sum() for q in (a, b)); f = b[60:120, 170:231].max()
check(0.8 < lb / la < 1.2 and f < 120, f'just outside the sharp zone: light {100 * lb / la:.0f} % of the live view, one-frame spark at {f:.0f} (base 48)')
a, b = (R(n)[315:445, 495:625, 0] for n in ('fg_near_live', 'fg_near')); la, lb = (np.maximum(q - 48, 0).sum() for q in (a, b))
check(0.94 < lb / la < 1.06, f'light on a blurred object in front: {100 * lb / la:.0f} % of the live view')
def disc_light(n, r):
    v = R(n) / 255; v = np.where(v <= 0.04045, v / 12.92, ((v + 0.055) / 1.055) ** 2.4).mean(2); d = np.hypot(xx - 560, yy - 380); return np.maximum(v - np.median(v[(d > r + 6) & (d < r + 16)]), 0)[d < r].sum()
for n, r, want, t in (('fg_lamp', 139, 14000, 'strong'), ('fg_lamp_mid', 62, 1952, 'medium')):
    v = disc_light(n, r) / want; check(0.85 < v < 1.2, f'photo, small lamp on an object with {t} blur: {100 * v:.0f} % of the light of a calculated lens')
m = np.hypot(xx - 560, yy - 380) < 112; a, b = (np.percentile(R(n)[..., 0][m], 1) for n in ('fg_close_live', 'fg_close'))
check(min(a, b) > 250, f'light much nearer than the focus: a full round disc, darkest part {a:.0f} live, {b:.0f} photo (of 255)')
def disc(g): m = g > 0.25 * np.percentile(g, 99.5); return np.sqrt(m.sum() / np.pi), np.hypot(xx - 560, yy - 380)[m].max()
a, b = R('fg_over_live_d')[..., 1], R('fg_over_d')[..., 1]; (la, fa), (lb, fb) = disc(a), disc(b)
check(abs(lb / la - 1) < 0.05 and fb / lb < 1.12, f'photo, light on an object far over the blur limit: disc of {lb:.0f} px, live {la:.0f}, farthest point {fb / lb:.2f} of that')
check(b.min() > a.min() - 3, f'same, behind the object: darkest {b.min():.0f}, live {a.min():.0f}')
a, b = R('fg_over_live_l'), R('fg_over_l'); m = np.hypot(xx - 560, yy - 380) > 260; e = np.abs(b - a)[m]
check(np.sqrt((e ** 2).mean()) < 12, f'same, lights behind the object: off by {np.sqrt((e ** 2).mean()):.1f} rms, mean {(b - a)[m].mean():+.1f}')
a, b = (R(n)[395:425, 255:290].mean() for n in ('fg_below_live', 'fg_below'))
check(abs(b - a) < 10, f'photo, object just below the blur limit: it hides the lights behind it as in the live view, {b:.0f}, live {a:.0f} (v1.3.1: 203)')
def weave(n, x0, x1, y0, y1):
    g = R(n)[y0:y1, x0:x1, 1]; q = np.hypot(*np.meshgrid(np.fft.rfftfreq(x1 - x0), np.fft.fftfreq(y1 - y0))) > 1 / 30
    return np.fft.irfft2(np.fft.rfft2(g) * q, g.shape)[15:-15, 15:-15].std()
v = weave('fg_small_live', 470, 650, 290, 470); check(v < 5, f'small light on an object at the blur limit: woven pattern {v:.1f} of 255 (v1.3.1: 13)')
for n, t, old in (('fg_neon_live', 'blurred', 28), ('fg_neon2_live', 'sharp', 7)):
    v = weave(n, 370, 650, 320, 430); check(v < 5, f'{t} lights behind a blurred object: woven pattern {v:.1f} of 255 (v1.3.1: {old})')
s = R('fg_light')[10:125, 150:236, 0].max(); check(s < 60, f'one-frame spark far out of focus: at {s:.0f} (base 48; without the limit 187, v1.2.5 180)')
sys.exit(bad > 0)
