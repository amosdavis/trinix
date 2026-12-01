"""tests/openai/openai.py GUESTPORT REFPORT TRILMOUT - the requests of tests/openai/run.sh.

Sends the same requests to nn/trilm/serve.ty inside trinix (GUESTPORT,
forwarded by trivm -N) and to the same program under CPython
(REFPORT, run with --no-reuse, so every answer there is computed from
an empty cache) and compares the answers, ids and times left out.
TRILMOUT is what nn/trilm/trilm.ty prints for "#n=8" and FRANCE: the
greedy completion must be the same text (the same repetition penalty).
Prints an "ok" or "FAIL" line per check; exits 1 after a failure.
Only the standard library: the openai package is not needed."""
import http.client
import json
import socket
import sys

guest, ref = int(sys.argv[1]), int(sys.argv[2])
trilm = open(sys.argv[3]).read()
FRANCE = "The capital of France is"
fail = 0


def say(ok, what):
    global fail
    print(("ok   " if ok else "FAIL ") + what)
    fail |= not ok


def call(port, method, path, body=None, raw=None):
    """(status, headers, body bytes)"""
    c = http.client.HTTPConnection("127.0.0.1", port, timeout=600)
    data = raw if raw is not None else (json.dumps(body).encode() if body is not None else None)
    c.request(method, path, data, {"Content-Type": "application/json"} if data else {})
    r = c.getresponse()
    out = r.status, {k.lower(): v for k, v in r.getheaders()}, r.read()
    c.close()
    return out


def strip(j):
    """an answer without what differs between runs"""
    if isinstance(j, dict):
        return {k: strip(v) for k, v in j.items() if k not in ("id", "created")}
    if isinstance(j, list):
        return [strip(v) for v in j]
    return j


def same(what, method, path, body=None, raw=None):
    """the guest's answer equals the reference's; returns the guest's JSON"""
    g = call(guest, method, path, body, raw)
    r = call(ref, method, path, body, raw)
    try:
        gj, rj = json.loads(g[2]), json.loads(r[2])
    except ValueError:
        say(False, f"{what}: not JSON: {g[2][:200]!r}")
        return None
    ok = g[0] == r[0] and strip(gj) == strip(rj) and g[1].get("content-length") == str(len(g[2]))
    detail = ""
    if "choices" in gj:
        ch = gj["choices"][0]
        detail = repr(ch["message"]["content"] if "message" in ch else ch["text"])
        detail += f", {gj['usage']['completion_tokens']} tokens, {ch['finish_reason']}"
    elif "error" in gj:
        detail = f"{g[0]} {gj['error']['message'][:50]}"
    say(ok, f"{what}: {detail} (the same from CPython)" if ok else f"{what}:\n  trinix {g[0]} {gj}\n  python {r[0]} {rj}")
    return gj


def stream(port, path, body):
    """the events of a streamed answer: (status, content type, [json or 'DONE'])"""
    status, head, data = call(port, "POST", path, dict(body, stream=True))
    events = []
    for block in data.decode().split("\n\n"):
        if block.startswith("data: "):
            p = block[6:]
            events.append("DONE" if p == "[DONE]" else json.loads(p))
        elif block.strip():
            events.append(None)
    return status, head.get("content-type", ""), events


got = same("GET /v1/models", "GET", "/v1/models")
say(got is not None and [m["id"] for m in got["data"]] == ["trilm-99m"], "the model list names trilm-99m")
got = same("a greedy completion", "POST", "/v1/completions",
           {"model": "trilm-99m", "prompt": FRANCE, "max_tokens": 8, "temperature": 0})
full = got["choices"][0]["text"] if got else ""
say(FRANCE + full + "\n" == trilm, f"the same text as trilm.ty: {trilm.strip()!r}")
hi = {"model": "trilm-99m", "messages": [{"role": "user", "content": "Hi"}], "max_tokens": 8, "temperature": 0}
chat = same("a greedy chat completion", "POST", "/v1/chat/completions", hi)

# streamed: the same text in deltas, the chunk shape, [DONE] last
st, ctype, ev = stream(guest, "/v1/chat/completions", dict(hi, stream_options={"include_usage": True}))
ok = st == 200 and ctype.startswith("text/event-stream") and ev and ev[-1] == "DONE" and None not in ev
text, reason, usage = "", None, None
if ok and chat:
    for e in ev[:-1]:
        ok = ok and e["object"] == "chat.completion.chunk"
        if e["choices"]:
            text += e["choices"][0]["delta"].get("content", "")
            reason = e["choices"][0]["finish_reason"] or reason
        if e.get("usage"):
            usage = e["usage"]
    ok = ok and ev[0]["choices"][0]["delta"].get("role") == "assistant"
    ok = ok and text == chat["choices"][0]["message"]["content"] and reason == chat["choices"][0]["finish_reason"]
    ok = ok and usage == chat["usage"]
say(bool(ok), f"the chat streamed: {len(ev) - 1} events, deltas joined = the answer above, usage last, then [DONE]")

# the cache: this chat goes on from the last one (trinix reuses it, CPython does not)
if chat:
    more = dict(hi, max_tokens=4, messages=hi["messages"] + [
        {"role": "assistant", "content": chat["choices"][0]["message"]["content"]},
        {"role": "user", "content": [{"type": "text", "text": "What is your name?"}]}])
    same("a chat that goes on (the cache reused in trinix)", "POST", "/v1/chat/completions", more)

same("drawn at temperature 0.8 with a seed", "POST", "/v1/completions",
     {"prompt": "Once upon a time", "max_tokens": 6, "temperature": 0.8, "seed": 7})
same("the penalties: no repetition penalty, frequency and presence", "POST", "/v1/completions",
     {"prompt": "Once upon a time", "max_tokens": 6, "temperature": 0, "repetition_penalty": 1,
      "frequency_penalty": 0.5, "presence_penalty": 0.25})
stop = full[len(full) // 2:len(full) // 2 + 2]           # a stop string in the middle of the greedy text
got = same(f"a stop string ({stop!r})", "POST", "/v1/completions",
           {"prompt": FRANCE, "max_tokens": 8, "temperature": 0, "stop": ["zzz", stop]})
st, ctype, ev = stream(guest, "/v1/completions", {"prompt": FRANCE, "max_tokens": 8, "temperature": 0, "stop": stop})
text = "".join(e["choices"][0]["text"] for e in ev if e not in ("DONE", None) and e["choices"])
say(st == 200 and got and text == full[:full.find(stop)] == got["choices"][0]["text"] and
    ev[-2]["choices"][0]["finish_reason"] == "stop", f"a stop string streamed: {text!r}")
same("text a str cannot hold (CJK, an emoji, escapes) becomes '?'", "POST", "/v1/completions",
     raw='{"prompt": "Caf\\u00e9 你\U0001F600 \\ud83d\\ude00\\n\\"x\\"", "max_tokens": 2, "temperature": 0}'.encode())

# a client that goes away in the middle of a stream; the server stays
s = socket.create_connection(("127.0.0.1", guest), timeout=600)
body = json.dumps({"prompt": "One two three", "max_tokens": 8, "temperature": 0, "stream": True}).encode()
s.sendall(b"POST /v1/completions HTTP/1.1\r\nHost: x\r\nContent-Length: %d\r\n\r\n" % len(body) + body)
seen = b""
while b'"text":"' not in seen:
    b = s.recv(4096)
    if not b:
        break
    seen += b
s.close()
say(b'"text":"' in seen, "a client that leaves after the first chunk")

same("an unknown path", "GET", "/v1/nothing")
same("GET where POST is wanted", "GET", "/v1/completions")
same("a broken JSON body", "POST", "/v1/completions", raw=b'{"prompt": "x", "max_tokens": }')
same("a prompt longer than the context", "POST", "/v1/completions", {"prompt": "one two " * 200, "max_tokens": 1})
sys.exit(fail)
