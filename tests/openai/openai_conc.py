"""tests/openai/openai_conc.py GUESTPORT REFPORT - many clients at once (tests/openai/run.sh).

After tests/openai/openai.py: nn/trilm/serve.ty in trinix (GUESTPORT) with
several clients at the same time. Three streams with different
parameters run together, their tokens interleave and each text equals
the reference's (REFPORT: the same program under CPython, every request
there alone); /v1/models and /health are answered while a long
generation runs (their latency is printed); keep-alive and pipelining
on one connection, a stream included; a client that drops mid-stream
does not disturb the other stream; 24 connections (more than the 16
files a process once had) are open at once and
answered in the reverse order of their arrival. Ends with the request
that shuts the guest down. Prints "ok" or "FAIL" lines; exits 1 after a
failure. Only the standard library."""
import http.client
import json
import socket
import sys
import threading
import time

guest, ref = int(sys.argv[1]), int(sys.argv[2])
fail = 0


def say(ok, what):
    global fail
    print(("ok   " if ok else "FAIL ") + what, flush=True)
    fail |= not ok


def reference(body):
    """the text and finish reason of body served alone (non-streamed) by the reference"""
    c = http.client.HTTPConnection("127.0.0.1", ref, timeout=600)
    c.request("POST", "/v1/completions", json.dumps(body), {"Content-Type": "application/json"})
    j = json.loads(c.getresponse().read())
    c.close()
    return j["choices"][0]["text"], j["choices"][0]["finish_reason"]


def stream(body, out, key, started=None, drop=0):
    """a streamed completion on a connection of its own: out[key] =
    (status, text, arrival time of each text chunk, finish reason, end time);
    started is set at the first chunk; drop: leave after that many chunks"""
    c = http.client.HTTPConnection("127.0.0.1", guest, timeout=600)
    c.request("POST", "/v1/completions", json.dumps(dict(body, stream=True)), {"Content-Type": "application/json"})
    r = c.getresponse()
    text, times, finish = "", [], None
    while True:
        line = r.readline()
        if not line or line.strip() == b"data: [DONE]":
            break
        if not line.startswith(b"data: "):
            continue
        ch = json.loads(line[6:])["choices"][0]
        finish = ch["finish_reason"] or finish
        if ch["text"]:
            text += ch["text"]
            times.append(time.monotonic())
            if started:
                started.set()
            if drop and len(times) >= drop:
                break
    out[key] = (r.status, text, times, finish, time.monotonic())
    c.close()


def together(bodies, drops=None):
    """the bodies as streams at the same time; their results by index"""
    out = {}
    ts = [threading.Thread(target=stream, args=(b, out, i, None, (drops or {}).get(i, 0)))
          for i, b in enumerate(bodies)]
    for t in ts:
        t.start()
    for t in ts:
        t.join()
    return [out[i] for i in range(len(bodies))]


def response(f):
    """one HTTP response from a socket's file: (status, headers, body),
    the body by Content-Length or chunked"""
    status = int(f.readline().split()[1])
    head = {}
    while True:
        line = f.readline().decode().strip()
        if not line:
            break
        k, v = line.split(":", 1)
        head[k.lower()] = v.strip()
    if "content-length" in head:
        return status, head, f.read(int(head["content-length"]))
    body = b""
    while head.get("transfer-encoding") == "chunked":
        n = int(f.readline().strip(), 16)
        body += f.read(n + 2)[:n]
        if n == 0:
            break
    return status, head, body


def get(path, port=guest):
    """(status, the JSON without its times)"""
    c = http.client.HTTPConnection("127.0.0.1", port, timeout=600)
    c.request("GET", path)
    r = c.getresponse()
    j = json.loads(r.read())
    for m in j.get("data", [j]):
        m.pop("created", None)
    out = r.status, j
    c.close()
    return out


# three streams with different parameters, alone and then together
A = {"prompt": "Once upon a time", "max_tokens": 8, "temperature": 0.8, "seed": 11}
B = {"prompt": "The best way to learn", "max_tokens": 8, "temperature": 0, "repetition_penalty": 1}
C = {"prompt": "In 1969, the first", "max_tokens": 8, "temperature": 0, "frequency_penalty": 0.5}
want = [reference(b) for b in (A, B, C)]
t0 = time.monotonic()
alone = together([A])[0]
t1 = time.monotonic()
say(alone[1] == want[0][0], f"one stream alone: {alone[1]!r}, {len(alone[2])} chunks in {t1 - t0:.1f} s, "
    f"{(len(alone[2]) - 1) / max(alone[2][-1] - alone[2][0], 1e-9):.2f} tokens/s while generating")
t0 = time.monotonic()
got = together([A, B, C])
t1 = time.monotonic()
for name, g, w in zip("ABC", got, want):
    say(g[0] == 200 and (g[1], g[3]) == w, f"stream {name} beside two others: {g[1]!r}, {g[3]} (the same as alone in CPython)"
        if (g[1], g[3]) == w else f"stream {name}: trinix {g[1]!r} {g[3]}, python {w}")
events = sorted((t, i) for i, g in enumerate(got) for t in g[2])
lo, hi = max(g[2][0] for g in got), min(g[2][-1] for g in got)
run, longest, prev = 0, 0, None
for t, i in events:
    if lo <= t <= hi:
        run = run + 1 if i == prev else 1
        longest = max(longest, run)
        prev = i
chunks = sum(len(g[2]) for g in got)
say(lo < hi and longest <= 2, f"the three interleave token by token ({''.join('ABC'[i] for t, i in events)}; "
    f"all three generating at once, at most {longest} chunks of one in a row); {chunks} chunks in {t1 - t0:.1f} s: "
    f"{chunks / (t1 - t0):.2f} tokens/s in all, {chunks / 3 / (t1 - t0):.2f} per stream")

# cheap requests while a long generation runs
L = {"prompt": "Here is a long story about a dog:", "max_tokens": 16, "temperature": 0}
out, first = {}, threading.Event()
th = threading.Thread(target=stream, args=(L, out, 0, first))
th.start()
first.wait(600)
lat = []
for path in ("/v1/models", "/health", "/v1/models", "/health"):
    t = time.monotonic()
    g = get(path)
    lat.append((path, time.monotonic() - t, time.monotonic(), g == get(path, ref)))
th.join()
long = out[0]
say(all(ok for p, d, at, ok in lat) and all(at < long[2][-1] for p, d, at, ok in lat),
    "GET /v1/models and /health answered while a stream runs, before its last token: " +
    ", ".join(f"{p} {d * 1000:.0f} ms" for p, d, at, ok in lat))
say((long[1], long[3]) == reference(L), f"the long stream beside them: {len(long[2])} chunks, the same as alone")

# keep-alive: one connection, requests one after another, a stream among
# them, then two pipelined
s = socket.create_connection(("127.0.0.1", guest), timeout=600)
f = s.makefile("rb")
P = {"prompt": "Keep alive", "max_tokens": 2, "temperature": 0}
s.sendall(b"GET /health HTTP/1.1\r\nHost: x\r\n\r\n")
r1 = response(f)
body = json.dumps(P).encode()
s.sendall(b"POST /v1/completions HTTP/1.1\r\nHost: x\r\nContent-Length: %d\r\n\r\n" % len(body) + body)
r2 = response(f)
body = json.dumps(dict(P, stream=True)).encode()
s.sendall(b"POST /v1/completions HTTP/1.1\r\nHost: x\r\nContent-Length: %d\r\n\r\n" % len(body) + body)
r3 = response(f)
s.sendall(b"GET /health HTTP/1.1\r\nHost: x\r\n\r\nGET /v1/models HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n")
r4, r5 = response(f), response(f)
rest = f.read()
s.close()
text = "".join(json.loads(e[6:])["choices"][0]["text"] for e in r3[2].decode().split("\n\n") if e.startswith("data: {"))
ok = [r[0] for r in (r1, r2, r3, r4, r5)] == [200] * 5 and json.loads(r1[2]) == {"status": "ok"}
ok = ok and all(r[1].get("connection") == "keep-alive" for r in (r1, r2, r3, r4)) and r5[1].get("connection") == "close"
ok = ok and r3[1].get("transfer-encoding") == "chunked" and r3[2].endswith(b"data: [DONE]\n\n")
ok = ok and json.loads(r2[2])["choices"][0]["text"] == text == reference(P)[0] and rest == b""
say(ok, f"keep-alive: 5 requests on one connection (health, a completion {text!r}, the same streamed and "
    "chunked, then two pipelined, the last with Connection: close, which closes it)")

# a client leaves mid-stream; the other stream goes on
S1 = {"prompt": "One, two, three, four,", "max_tokens": 10, "temperature": 0}
S2 = {"prompt": "Alpha, beta,", "max_tokens": 10, "temperature": 0}
g1, g2 = together([S1, S2], {1: 1})
say((g1[1], g1[3]) == reference(S1) and len(g2[2]) == 1,
    f"a client leaves after its first chunk; the other stream: {g1[1]!r}, the same as alone")

# 24 connections at once: each sends half a request, then they finish
# in the reverse order (a server that took one connection at a time
# would wait for the first forever) and ask again on the same connection
conns = [socket.create_connection(("127.0.0.1", guest), timeout=120) for i in range(24)]
for c in conns:
    c.sendall(b"GET /health HTTP/1.1\r\nHost: x\r\n")
files = [c.makefile("rb") for c in conns]
answers = []
for c, f in reversed(list(zip(conns, files))):
    c.sendall(b"\r\n")
    answers.append(response(f)[0])
for c, f in zip(conns, files):
    c.sendall(b"GET /v1/models HTTP/1.1\r\nHost: x\r\n\r\n")
    answers.append(response(f)[0])
for c in conns:
    c.close()
say(answers == [200] * 48, "24 connections open at once, answered in the reverse order, then again on each")

st, j = get("/v1/models/trilm-99m")
say(st == 200 and (st, j) == get("/v1/models/trilm-99m", ref), "a request after all that (the guest stops after it)")
sys.exit(fail)
