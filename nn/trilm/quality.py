"""quality.py MODEL.tlm HFDIR TEXT - what the integer model costs.

Compares the integer reference (tlm.py, which trinix reproduces exactly)
with the original checkpoint in fp32 (transformers + torch): the
tokenizer on a few strings, top-1 agreement and perplexity with the text
fed in (teacher forcing, up to 256 tokens), and greedy continuations of
a few prompts. Needs torch and transformers (not part of `make trilm`).
"""
import math
import os
import sys

import numpy as np
import torch
import transformers as tf

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tlm  # noqa: E402

PROMPTS = ["Once upon a time", "The capital of France is", "def fibonacci(n):",
           "A ternary computer is", "The meaning of life is"]
TOKTEXT = ["Hello, world!", "it's   three  spaces\n\n\tand tabs", "x = 12345 + 0.5;  # é ü 日本",
           "<|endoftext|>new doc", "they'll've we're 'quoted' — dash…", "    indented code\n        more"]


def run(m, ids, logits=True):
    """feed ids from position 0; the logits after each one (or None)"""
    out = []
    for pos, t in enumerate(ids):
        m.embed(t)
        for l in range(m.nlayers):
            m.attn(l, pos)
            m.mlp(l)
        if logits:
            m.head()
            out.append(m.logits.astype(np.float64) / 3 ** tlm.LU)
    return out


def greedy(m, ids, n):
    run(m, ids[:-1], False)
    pos, t, out = len(ids) - 1, ids[-1], []
    for _ in range(n):
        m.embed(t)
        for l in range(m.nlayers):
            m.attn(l, pos)
            m.mlp(l)
        t = m.head()
        out.append(t)
        pos += 1
    return out


def main():
    path, hf, text = sys.argv[1], sys.argv[2], open(sys.argv[3]).read()
    m = tlm.Model(path)
    tok = tf.AutoTokenizer.from_pretrained(hf)
    ref = tf.AutoModelForCausalLM.from_pretrained(hf, dtype=torch.float32)
    ok = 0
    for s in TOKTEXT:
        a, b = m.encode(s), tok(s).input_ids
        ok += a == b
        if a != b:
            print("tokenizer differs:", repr(s), a, b)
    print(f"tokenizer: {ok}/{len(TOKTEXT)} strings encode as Hugging Face's")

    ids = tok(text).input_ids[:min(256, m.ctx)]
    with torch.no_grad():
        fl = ref(torch.tensor([ids])).logits[0].double().numpy()
    il = np.array(run(tlm.Model(path), ids))
    top = (fl.argmax(1) == il.argmax(1)).mean()

    def ppl(lg):
        lg = lg[:-1] - lg[:-1].max(1, keepdims=True)
        lp = lg - np.log(np.exp(lg).sum(1, keepdims=True))
        return math.exp(-lp[np.arange(len(ids) - 1), ids[1:]].mean())
    p = torch.softmax(torch.tensor(fl), -1).numpy()
    q = torch.softmax(torch.tensor(il), -1).numpy()
    kl = (p * (np.log(p + 1e-30) - np.log(q + 1e-30))).sum(1).mean()
    print(f"{len(ids)} tokens of text: top-1 agreement {top * 100:.1f}%, perplexity fp32 {ppl(fl):.2f}, "
          f"integer {ppl(il):.2f}, mean KL(fp32 || integer) {kl:.4f}")
    for s in PROMPTS:
        ids = tok(s).input_ids
        with torch.no_grad():
            g = ref.generate(torch.tensor([ids]), max_new_tokens=24, do_sample=False)[0, len(ids):].tolist()
        mi = tlm.Model(path)
        gi = greedy(mi, ids, 24)
        same = next((i for i in range(24) if g[i] != gi[i]), 24)
        print(f"{s!r}: the first {same}/24 tokens agree")
        print("   fp32:   ", repr(tok.decode(g)))
        print("   integer:", repr("".join(mi.piece(t) for t in gi)))


if __name__ == "__main__":
    main()
