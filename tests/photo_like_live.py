# Compares the photo averaged as real light with the live view: shape and brightness of light discs, large lights, and a one-frame spark.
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
a, b = R('fg_near_live')[..., 0], R('fg_near')[..., 0]; la, lb = (np.maximum(q[150:250, 80:180] - 48, 0).sum() for q in (a, b)); f = b[60:120, 170:231].max()
check(0.8 < lb / la < 1.2 and f < 120, f'just outside the sharp zone: light {100 * lb / la:.0f} % of the live view, one-frame spark at {f:.0f} (base 48)')
a, b = (R(n)[315:445, 495:625, 0] for n in ('fg_near_live', 'fg_near')); la, lb = (np.maximum(q - 48, 0).sum() for q in (a, b))
check(0.94 < lb / la < 1.06, f'light on a blurred object in front: {100 * lb / la:.0f} % of the live view')
m = np.hypot(xx - 560, yy - 380) < 112; a, b = (np.percentile(R(n)[..., 0][m], 1) for n in ('fg_close_live', 'fg_close'))      # geometric radius 123
check(min(a, b) > 250, f'light much nearer than the focus: a full round disc, darkest part {a:.0f} live, {b:.0f} photo (of 255)')
s = R('fg_light')[10:125, 150:236, 0].max(); check(s < 60, f'one-frame spark far out of focus: at {s:.0f} (base 48; without the limit 187, v1.2.5 180)')
sys.exit(bad > 0)
