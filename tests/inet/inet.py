# tests/inet/inet.py OUTDIR - the host side of tests/inet/run.sh: an HTTP
# server on 127.0.0.1 (the guest reaches it as 10.0.2.2), and a client
# that fetches the guest's httpd through the -N port forward.
import http.server, os, socket, sys, threading, time, urllib.request

out = sys.argv[1]
www = os.path.join(out, "www")
os.makedirs(www, exist_ok=True)
with open(os.path.join(www, "hi.txt"), "w") as f:
    f.write("hello from the host\n")
big = "".join("line %d of a file the guest fetches over TCP\n" % i for i in range(3000))
with open(os.path.join(www, "big.txt"), "w") as f:
    f.write(big)

class H(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *a, **k): super().__init__(*a, directory=www, **k)
    def log_message(self, *a): pass

srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
threading.Thread(target=srv.serve_forever, daemon=True).start()
def forwarded(path, guestport):
    """the host port the emulator listens on for guestport: it picks a
    free one for -N 0:G and writes them to $TRIVM_FORWARDS (path)"""
    end = time.time() + 600
    while time.time() < end:
        try:
            with open(path) as f:
                for line in f:
                    h, g = line.split()
                    if int(g) == guestport: return int(h)
        except OSError:
            pass
        time.sleep(0.1)
    raise SystemExit("no forward for guest port %d in %s" % (guestport, path))

with open(os.path.join(out, "ports.tmp"), "w") as f:
    f.write("%d\n" % srv.server_address[1])
os.rename(os.path.join(out, "ports.tmp"), os.path.join(out, "ports"))
fwd = forwarded(os.path.join(out, "fwd"), 8080)
back = forwarded(os.path.join(out, "fwd"), 9999)

# fetch the guest's page once its httpd is up, then tell the guest how
# it went through the second forward (it waits there with nc -l): no
# step depends on how fast either side is
result = "no answer"
end = time.time() + 600
while time.time() < end:
    try:
        body = urllib.request.urlopen("http://127.0.0.1:%d/g.txt" % fwd, timeout=5).read().decode()
        result = "ok" if body == "guest page\n" else "bad body %r" % body
        break
    except Exception:
        time.sleep(0.2)
while time.time() < end:
    try:
        c = socket.create_connection(("127.0.0.1", back), timeout=5)
        c.sendall(("HOST-RESULT " + result + "\n").encode())
        c.close()
        break
    except Exception:
        time.sleep(0.2)
