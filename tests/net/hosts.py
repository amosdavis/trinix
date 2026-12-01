"""tests/net/hosts.py - the host side of tests/net/run.sh.

Starts a UDP echo server and a TCP echo server on 127.0.0.1, finds a
port nobody listens on and a free port for trivm -N, and prints the
four ports on one line: "udp tcp closed fwd". Then it connects to the
forward (retrying until trivm listens), sends "fwd hello", expects
"FWD HELLO" back (the guest upper-cases it), closes, and writes the
outcome to OUTDIR/fwd.result. It runs until killed.
"""
import socket
import sys
import threading
import time


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


def udp_echo(s):
    while True:
        data, addr = s.recvfrom(2048)
        s.sendto(data, addr)


def tcp_conn(c):
    while True:
        data = c.recv(4096)
        if not data:
            break
        c.sendall(data)
    c.close()


def tcp_echo(s):
    while True:
        c, _ = s.accept()
        threading.Thread(target=tcp_conn, args=(c,), daemon=True).start()


def fwd_client(port, result):
    out = "no connection"
    deadline = time.time() + 30
    while time.time() < deadline:
        try:
            c = socket.create_connection(("127.0.0.1", port), timeout=10)
        except OSError:
            time.sleep(0.05)
            continue
        try:
            c.sendall(b"fwd hello")
            got = b""
            while len(got) < 9:
                d = c.recv(64)
                if not d:
                    break
                got += d
            out = "ok" if got == b"FWD HELLO" else "got %r" % got
        except OSError as e:
            out = "error %s" % e
        c.close()
        break
    with open(result, "w") as f:
        f.write(out + "\n")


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


def main():
    outdir = sys.argv[1]
    u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    u.bind(("127.0.0.1", 0))
    t = socket.socket()
    t.bind(("127.0.0.1", 0))
    t.listen(8)
    closed = free_port()
    threading.Thread(target=udp_echo, args=(u,), daemon=True).start()
    threading.Thread(target=tcp_echo, args=(t,), daemon=True).start()
    print(u.getsockname()[1], t.getsockname()[1], closed, flush=True)
    fwd_client(forwarded(outdir + "/fwd", 7777), outdir + "/fwd.result")
    while True:
        time.sleep(60)


main()
