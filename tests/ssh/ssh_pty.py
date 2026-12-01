#!/usr/bin/env python3
"""tests/ssh/ssh_pty.py - drive an interactive ssh session through a pty.

    python3 -I tests/ssh/ssh_pty.py SCRIPT -- ssh ARGS...

ssh runs on a pseudo-terminal of its own (24 rows, 80 columns), as it
would in a terminal window. SCRIPT is a file of lines:

    >TEXT      typed (\\r, \\n, \\x03 and the like are understood)
    ?REGEX     wait until the output after the last match matches (ANSI
               codes and CRs taken off first; ^ and $ work per line)
    !size R C  resize the terminal (ssh sends the new size)
    !end       wait for ssh to exit; its status is ours

Every wait lasts at most $SSH_WAIT seconds (default 60). The output goes
to stdout as it comes; a wait that runs out says so and exits 124.
"""
import codecs, fcntl, os, pty, re, select, signal, struct, sys, termios, time

ANSI = re.compile(r"\x1b\[[0-9;?]*[A-Za-z@]|\x1b[78=>()][0-9A-B]?|\x1b\][^\x07]*\x07|\r")


def unescape(s):
    esc = {"r": "\r", "n": "\n", "t": "\t", "e": "\x1b", "\\": "\\"}
    return re.sub(r"\\(x[0-9a-fA-F]{2}|[rnte\\])",
                  lambda m: chr(int(m.group(1)[1:], 16)) if m.group(1)[0] == "x" else esc[m.group(1)], s)


def setsize(fd, rows, cols):
    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))


def main():
    args = sys.argv[1:]
    script = open(args[0]).read().split("\n")
    cmd = args[args.index("--") + 1:]
    limit = float(os.environ.get("SSH_WAIT", "60"))
    pid, fd = pty.fork()
    if pid == 0:
        os.execvp(cmd[0], cmd)
    setsize(fd, 24, 80)
    out = b""
    seen = 0
    raw = open(os.environ["SSH_RAW"], "wb") if os.environ.get("SSH_RAW") else None
    shown = codecs.getincrementaldecoder("utf-8")("replace")   # a character may span reads

    def pump(timeout):
        nonlocal out
        r, _, _ = select.select([fd], [], [], timeout)
        if not r:
            return True
        try:
            b = os.read(fd, 65536)
        except OSError:
            return False
        if not b:
            return False
        out += b
        if raw:
            raw.write(b)
            raw.flush()
        sys.stdout.write(shown.decode(b))
        sys.stdout.flush()
        return True

    for line in script:
        if not line:
            continue
        if line.startswith(">"):
            os.write(fd, unescape(line[1:]).encode("utf-8"))
        elif line.startswith("?"):
            rx = re.compile(line[1:], re.M)
            end = time.time() + limit
            while True:
                text = ANSI.sub("", out.decode("utf-8", "replace"))
                m = rx.search(text, seen)
                if m:
                    seen = m.end()               # the next wait looks after this match
                    break
                if time.time() > end or not pump(min(0.5, max(0.01, end - time.time()))):
                    if not rx.search(ANSI.sub("", out.decode("utf-8", "replace")), seen):
                        sys.stdout.write("\nssh_pty: gave up waiting for /%s/\n" % line[1:])
                        os.kill(pid, signal.SIGKILL)
                        os.waitpid(pid, 0)
                        sys.exit(124)
        elif line.startswith("!size"):
            _, rows, cols = line.split()
            setsize(fd, int(rows), int(cols))
            os.kill(pid, signal.SIGWINCH)
        elif line == "!end":
            end = time.time() + limit
            while time.time() < end and pump(0.5):
                pass
            try:
                _, st = os.waitpid(pid, 0)
            except ChildProcessError:
                st = 0
            sys.exit(os.waitstatus_to_exitcode(st) if hasattr(os, "waitstatus_to_exitcode") else st >> 8)
    os.kill(pid, signal.SIGKILL)
    os.waitpid(pid, 0)
    sys.exit(0)


main()
