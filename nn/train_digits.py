#!/usr/bin/env python3
"""nn/train_digits.py - a ternary MLP for handwritten-looking digits,
trained on the host, run inside trinix by libtnn (os/lib/tnn.c) with TDOT.

The data is made here, not downloaded: each digit comes from a small
pixel font (two styles per digit), drawn into 28x28 with a random
rotation, shear, scale, offset and stroke width, then blurred and
noised. Every image is a function of the seed, so the data set needs no
license and no download.

Model: 784 -> 256 -> 10. Weights are ternary {-1, 0, +1} (TWN style:
threshold 0.7 * mean|w|, trained with a straight-through estimator).
Activations are integers 0..L (L = 40): pixels scaled from 0..255, and
the hidden layer after ReLU rescaled by its maximum. So inference is
integer only and trinix reproduces the host's numbers exactly:

    acc1 = T1 . xq          (exact integers)
    hq   = (max(acc1,0) * L + m/2) // m,  m = max of max(acc1,0)
    acc2 = T2 . hq,  prediction = the first argmax

Writes the model (TNN1 text) and a test set with the host's predictions.
usage: train_digits.py OUT_MODEL OUT_TESTSET [N_TEST]   (needs numpy)
"""
import sys
import numpy as np

L = 40                       # activation levels 0..L: 4 balanced trits (|v| <= 40)
H = 256
PLANES = 4

# two styles of each digit, 5 wide and 7 high ('#' = ink)
GLYPHS = {
    0: [" ### ,#   #,#  ##,# # #,##  #,#   #, ### ", " ### ,#   #,#   #,#   #,#   #,#   #, ### "],
    1: ["  #  , ##  ,  #  ,  #  ,  #  ,  #  , ### ", "   # ,  ## , # # ,   # ,   # ,   # ,   # "],
    2: [" ### ,#   #,    #,   # ,  #  , #   ,#####", " ### ,#   #,    #,  ## , #   ,#    ,#####"],
    3: ["#####,   # ,  #  ,   # ,    #,#   #, ### ", " ### ,#   #,    #,  ## ,    #,#   #, ### "],
    4: ["   # ,  ## , # # ,#  # ,#####,   # ,   # ", "#   #,#   #,#   #,#####,    #,    #,    #"],
    5: ["#####,#    ,#### ,    #,    #,#   #, ### ", "#####,#    ,#    , ### ,    #,    #,#### "],
    6: ["  ## , #   ,#    ,#### ,#   #,#   #, ### ", " ### ,#    ,#    ,#### ,#   #,#   #, ### "],
    7: ["#####,    #,   # ,  #  , #   , #   , #   ", "#####,    #,   # , ### ,  #  ,  #  ,  #  "],
    8: [" ### ,#   #,#   #, ### ,#   #,#   #, ### ", " ### ,#   #, # # ,  #  , # # ,#   #, ### "],
    9: [" ### ,#   #,#   #, ####,    #,   # , ##  ", " ### ,#   #,#   #, ####,    #,    #, ### "],
}
S = 8                                          # supersampling of the font


def glyph(d, style, width):
    """the glyph as a 7S x 5S float image, strokes about width font pixels"""
    rows = GLYPHS[d][style].split(",")
    g = np.array([[1.0 if ch == "#" else 0.0 for ch in r] for r in rows])
    big = np.kron(g, np.ones((S, S)))
    r = max(0, int(round((width - 1) * S / 2)))
    if r:                                      # thicker strokes: dilate
        out = big.copy()
        for dy in range(-r, r + 1):
            for dx in range(-r, r + 1):
                if dy * dy + dx * dx <= r * r:
                    out = np.maximum(out, np.roll(np.roll(big, dy, 0), dx, 1))
        big = out
    return big


def render(d, rng):
    """one 28x28 image (0..255) of digit d"""
    big = glyph(d, rng.integers(0, 2), rng.uniform(0.7, 1.6))
    h, w = big.shape
    ang = np.radians(rng.uniform(-14, 14))
    shear = rng.uniform(-0.25, 0.25)
    scale = rng.uniform(2.6, 3.4)                     # output pixels per font pixel
    cx, cy = 14 + rng.uniform(-2.5, 2.5), 14 + rng.uniform(-2.5, 2.5)
    yy, xx = np.mgrid[0:28, 0:28].astype(np.float64) + 0.5
    u, v = xx - cx, yy - cy
    c, s_ = np.cos(ang), np.sin(ang)
    fx = (c * u + s_ * v) / scale                     # inverse rotation, then scale
    fy = (-s_ * u + c * v) / scale
    fx = fx - shear * fy
    px = (fx + 2.5) * S
    py = (fy + 3.5) * S
    ix = np.clip(px.astype(int), 0, w - 1)
    iy = np.clip(py.astype(int), 0, h - 1)
    inside = (px >= 0) & (px < w) & (py >= 0) & (py < h)
    img = np.where(inside, big[iy, ix], 0.0)
    k = np.array([0.25, 0.5, 0.25])                   # a light blur
    img = np.apply_along_axis(lambda r: np.convolve(r, k, "same"), 1, img)
    img = np.apply_along_axis(lambda r: np.convolve(r, k, "same"), 0, img)
    img = img * rng.uniform(0.75, 1.0) + rng.normal(0, 0.04, img.shape)
    return np.clip(img * 255, 0, 255).astype(np.uint8).reshape(784)


def make_set(n, seed):
    rng = np.random.default_rng(seed)
    y = rng.integers(0, 10, n)
    x = np.stack([render(int(d), rng) for d in y])
    return x, y.astype(np.uint8)


def ternarize(w):
    d = 0.7 * np.mean(np.abs(w))
    t = np.sign(w) * (np.abs(w) > d)
    nz = np.abs(w)[np.abs(w) > d]
    return t, (nz.mean() if nz.size else 1.0)

def quant_in(x):
    return np.round(x.astype(np.float64) * L / 255.0)

def forward(x, w1, w2, train=False):
    t1, a1 = ternarize(w1)
    t2, a2 = ternarize(w2)
    h = (x @ t1.T) * a1
    r = np.maximum(h, 0)
    m = r.max(axis=1, keepdims=True) + 1e-9
    hq = np.round(r * L / m)
    z = (hq @ t2.T) * a2 / L
    return z, (t1, a1, t2, a2, h, r, m, hq)

def int_infer(xq, t1, t2):
    acc1 = xq.astype(np.int64) @ t1.astype(np.int64).T
    r = np.maximum(acc1, 0)
    m = r.max(axis=1, keepdims=True)
    hq = np.where(m > 0, (r * L + m // 2) // np.maximum(m, 1), 0)
    acc2 = hq @ t2.astype(np.int64).T
    return acc2, acc2.argmax(axis=1)

def train(epochs=6, seed=7, n=30000):
    rng = np.random.default_rng(seed)
    xtr, ytr = make_set(n, seed + 1)
    xtr = quant_in(xtr)
    w1 = rng.normal(0, 0.05, (H, 784))
    w2 = rng.normal(0, 0.1, (10, H))
    params = [w1, w2]
    m = [np.zeros_like(p) for p in params]
    v = [np.zeros_like(p) for p in params]
    lr, b1, b2, step = 2e-3, 0.9, 0.999, 0
    for ep in range(epochs):
        order = rng.permutation(len(xtr))
        for i in range(0, len(order), 128):
            idx = order[i:i + 128]
            x, y = xtr[idx], ytr[idx]
            z, (t1, a1, t2, a2, h, r, mx, hq) = forward(x, w1, w2, True)
            z = z - z.max(axis=1, keepdims=True)
            p = np.exp(z); p /= p.sum(axis=1, keepdims=True)
            g = p; g[np.arange(len(y)), y] -= 1; g /= len(y)
            gz = g * a2 / L                       # dz/d(hq @ t2.T)
            gt2 = gz.T @ hq                       # straight through to w2
            ghq = gz @ t2
            gr = ghq * L / mx                     # STE through rounding, max as a constant
            gh = gr * (h > 0)
            gt1 = (gh * a1).T @ x
            step += 1
            for k, gp in enumerate((gt1, gt2)):
                m[k] = b1 * m[k] + (1 - b1) * gp
                v[k] = b2 * v[k] + (1 - b2) * gp * gp
                mh, vh = m[k] / (1 - b1 ** step), v[k] / (1 - b2 ** step)
                params[k] -= lr * mh / (np.sqrt(vh) + 1e-8)
        lr *= 0.6
        print(f"epoch {ep + 1} done", file=sys.stderr)
    return w1, w2

def pack_row(t):
    n = (len(t) + 26) // 27
    words = []
    for c in range(n):
        w = 0
        for i in reversed(range(27)):
            k = c * 27 + i
            w = w * 3 + (int(t[k]) if k < len(t) else 0)
        words.append(w)
    return words

def main():
    out_model, out_test = sys.argv[1], sys.argv[2]
    ntest = int(sys.argv[3]) if len(sys.argv) > 3 else 200
    w1, w2 = train()
    t1, _ = ternarize(w1)
    t2, _ = ternarize(w2)
    xte, yte = make_set(5000, 99)                  # a seed of their own: unseen images
    xte = quant_in(xte)
    _, pred = int_infer(xte, t1, t2)
    print(f"host integer accuracy on 5000 test images: {(pred == yte).mean() * 100:.2f}%", file=sys.stderr)
    with open(out_model, "w") as f:
        f.write(f"TNN1 digits-mlp-ternary\nlevels {L} planes {PLANES}\nlayers 2\n")
        for t in (t1, t2):
            rows, cols = t.shape
            f.write(f"dense {rows} {cols} {(cols + 26) // 27}\n")
            for r in range(rows):
                f.write(" ".join(str(w) for w in pack_row(t[r])) + "\n")
    acc2, pred = int_infer(xte[:ntest], t1, t2)
    with open(out_test, "w") as f:
        f.write(f"TNNTEST {ntest} 784\n")
        for i in range(ntest):
            # label, the host's prediction and its logits, then the pixels as one char per level
            f.write(f"{yte[i]} {pred[i]} {' '.join(str(int(v)) for v in acc2[i])}\n")
            f.write("".join(chr(48 + int(v)) for v in xte[i]) + "\n")
    print(f"host accuracy on the {ntest} exported: {(pred == yte[:ntest]).mean() * 100:.2f}%", file=sys.stderr)

if __name__ == "__main__":
    main()
