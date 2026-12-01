"""tests/openai/openaimem.py GUESTPORT N MARK - the memory part of tests/openai/run.sh.

Sends serve.ty (inside trinix, GUESTPORT) N cheap requests, one after
another: the model list mostly, every tenth a one-token completion,
and requests that fail (bad JSON: 400, an unknown URL: 404), so that
every path of a request leaves its garbage. Then GET /v1/models/MARK
(a 404 that the guest waits for before it shows the server's pages).
Prints one line; exits 1 when an answer has the wrong status.

A connection closed without an answer is tried again, up to three
times (and counted); a server that died refuses them all."""
import http.client
import json
import sys
import time

port, n, mark = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3]


retried = 0


def call(method, path, body=None):
    global retried
    for attempt in range(4):
        try:
            c = http.client.HTTPConnection("127.0.0.1", port, timeout=600)
            c.request(method, path, body, {"Content-Type": "application/json"} if body else {})
            r = c.getresponse()
            r.read()
            c.close()
            return r.status
        except (http.client.RemoteDisconnected, ConnectionError) as e:
            if attempt == 3:
                raise
            retried += 1
            print(f"note: {method} {path}: {type(e).__name__}, tried again", flush=True)
            time.sleep(1)


bad = 0
kinds = {}
for i in range(n):
    if i % 10 == 0:
        what, want = "completion", 200
        got = call("POST", "/v1/completions", json.dumps({"prompt": f"Hi {i % 3}", "max_tokens": 1, "temperature": 0}))
    elif i % 10 == 5:
        what, want = "bad JSON", 400
        got = call("POST", "/v1/chat/completions", '{"messages": [' + "x" * (i % 50))
    elif i % 10 == 7:
        what, want = "unknown URL", 404
        got = call("GET", f"/v2/nothing/{i}")
    else:
        what, want = "models", 200
        got = call("GET", "/v1/models")
    kinds[what] = kinds.get(what, 0) + 1
    if got != want:
        bad += 1
        print(f"FAIL openai memory: request {i} ({what}) answered {got}, not {want}")
ok = call("GET", f"/v1/models/{mark}") == 404
print(f"{n} requests ({', '.join(f'{v} {k}' for k, v in kinds.items())}), {bad} wrong, {retried} tried again; mark {mark}: {'ok' if ok else 'FAIL'}")
sys.exit(1 if bad or not ok else 0)
