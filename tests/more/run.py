#!/usr/bin/env python3
import fcntl
import os
import pty
import re
import select
import signal
import struct
import subprocess
import tempfile
import termios
import time

os.chdir(os.path.join(os.path.dirname(__file__), "..", ".."))
img = "out/test-more.img"
subprocess.run(["sh", "os/mkdisk.sh", img], check=True, stdout=subprocess.DEVNULL)
subprocess.run(["out/tfs", "put", img, "tests/lib/autologin", "/etc/autologin"], check=True)
with tempfile.TemporaryDirectory() as directory:
    fixtures = {
        "pages": "".join("line%02d%s\n" % (i, " needle" if i in (20, 30) else "") for i in range(1, 41)),
        "special": "A\tB\x1b[31m\x00\r\x7f\n" + "w" * 45 + "TAIL\n",
        "second": "second-file\n",
        "empty": "",
        "large": "".join("row%04d%s\n" % (i, " target" if i == 850 else "") for i in range(1, 1001)),
        "boundary": "x" * 2048 + "\nlast-line\n",
        "unicode": "A\u200bB\u2028C\u202eD\u2060E \u041a\u0416\n",
        "grow": "seed\n",
    }
    for name, data in fixtures.items():
        path = os.path.join(directory, name)
        with open(path, "w") as stream:
            stream.write(data)
        subprocess.run(["out/tfs", "put", img, path, "/tmp/" + name], check=True)
    source = os.path.join(directory, "restore.c")
    with open(source, "w") as stream:
        stream.write('''#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <termios.h>
#include <sys/wait.h>
int main(void)
{
    struct termios before, after;
    memset(&before, 0, sizeof before);
    memset(&after, 0, sizeof after);
    if (tcgetattr(0, &before)) return 1;
    signal(SIGINT, SIG_IGN);
    int pid = fork();
    if (pid < 0) return 1;
    if (!pid) {
        char *args[] = { "more", "/tmp/pages", 0 };
        signal(SIGINT, SIG_DFL);
        execv("/bin/more", args);
        _exit(1);
    }
    waitpid(pid, 0, 0);
    if (tcgetattr(0, &after) || memcmp(&before, &after, sizeof before)) {
        puts("restore-failed");
        return 1;
    }
    puts("restore-ok");
    return 0;
}
''')
    assembly = os.path.join(directory, "restore.tas")
    obj = os.path.join(directory, "restore.o")
    binary = os.path.join(directory, "restore.trx")
    subprocess.run(["out/trc", "-I", "os/include", "-o", assembly, source], check=True)
    subprocess.run(["out/tas", "-o", obj, assembly], check=True)
    subprocess.run(["out/tld", "-o", binary, "out/os/lib/crt0.o", obj, "out/os/lib/libc.a"], check=True)
    subprocess.run(["out/tfs", "put", img, binary, "/bin/check-more"], check=True)
    source = os.path.join(directory, "mkneg.c")
    with open(source, "w") as stream:
        stream.write('''#include <stdio.h>
int main(void)
{
    FILE *f = fopen("/tmp/binary", "w");
    if (!f) return 1;
    fputc(-300, f);
    fputc(-1, f);
    fputc('X', f);
    fputc('\\n', f);
    fclose(f);
    return 0;
}
''')
    assembly = os.path.join(directory, "mkneg.tas")
    obj = os.path.join(directory, "mkneg.o")
    binary = os.path.join(directory, "mkneg.trx")
    subprocess.run(["out/trc", "-I", "os/include", "-o", assembly, source], check=True)
    subprocess.run(["out/tas", "-o", obj, assembly], check=True)
    subprocess.run(["out/tld", "-o", binary, "out/os/lib/crt0.o", obj, "out/os/lib/libc.a"], check=True)
    subprocess.run(["out/tfs", "put", img, binary, "/bin/mkneg"], check=True)

pid, fd = pty.fork()
if pid == 0:
    fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack("HHHH", 9, 40, 0, 0))
    os.execvp("timeout", ["timeout", "300", "out/trivm", "-d", img, "out/bios.trx"])
buf = b""
esc = re.compile(rb"\x1b7.*?\x1b8|\x1b\[[0-9;?!]*[A-Za-z~]|\x1b[78=>]|\r", re.S)
prompt = rb"root@trinix[^\n]*# "
frame = rb"\x1b\[H\x1b\[2J(.*?)\x1b\[0m\x1b\[K"


# the emulator's status line, drawn between any two bytes of the guest's
# output (more often under load): out of the text before matching
status = re.compile(rb"\x1b7\x1b\[1;\d+r\x1b\[\d+;1H\x1b\[7m.*?\x1b\[0m\x1b8", re.S)


def wait(keys, pattern):
    global buf
    mark = len(buf)
    if keys:
        os.write(fd, keys)
    deadline = time.monotonic() + 120
    while time.monotonic() < deadline:
        match = re.search(pattern, status.sub(b"", buf[mark:]), re.S)
        if match:
            return match.group(0)
        ready, _, _ = select.select([fd], [], [], min(1, deadline - time.monotonic()))
        if ready:
            buf += os.read(fd, 65536)
    raise AssertionError("waiting for %r after %r" % (pattern, keys))


def screen(keys, first=None, contains=None):
    output = wait(keys, frame)
    plain = esc.sub(b"", output)
    if first is not None:
        assert plain.startswith(first), plain
    if contains is not None:
        assert contains in plain, plain
    return output


try:
    wait(b"", rb"Type 'help'")
    screen(b"more /tmp/pages\r", b"line01line02line03line04line05line06line07", b"%")
    screen(b" ", b"line08")
    screen(b"b", b"line01")
    screen(b"f", b"line08")
    screen(b"k", b"line01")
    screen(b"\r", b"line02")
    screen(b"j", b"line03")
    screen(b"g", b"line01")
    wait(b"/", rb"\x1b\[K/")
    screen(b"needle\r", b"line20 needle")
    screen(b"n", b"line30 needle")
    screen(b"G", b"line34", b"100% (END)")
    screen(b"g", b"line01")
    screen(b"h", contains=b"Space/f")
    wait(b"q", prompt)
    print("ok   more paging, line movement, back, start/end, search/next, help, quit")
    output = screen(b"more /tmp/special /tmp/second\r", b"A       B^[[31m^@^M^?", b"TAIL")
    assert b"\x1b[31m" not in output, output
    assert b"\x1b[2;1H" + b"w" * 40 in output, output
    assert b"\x1b[3;1HwwwwwTAIL" in output, output
    screen(b":n", b"second-file", b"(END)")
    screen(b":p", b"A       B")
    wait(b"q", prompt)
    screen(b"more /tmp/empty\r", contains=b"100% (END)")
    wait(b"q", prompt)
    print("ok   more wrapping, tabs, escaped controls, multiple files, empty input")
    screen(b"more /tmp/large\r", b"row0001")
    wait(b"/", rb"\x1b\[K/")
    screen(b"target\r", b"row0850 target")
    screen(b"n", contains=b"pattern not found")
    screen(b"G", b"row0994", b"100% (END)")
    screen(b"g", b"row0001")
    wait(b"q", prompt)
    screen(b"more /tmp/boundary\r", b"x" * 40)
    screen(b"G", contains=b"last-line")
    wait(b"q", prompt)
    print("ok   more incremental input, search across reads, missing match, cached backtracking")
    screen(b"cat /tmp/pages | more\r", b"line01", b"stdin")
    screen(b" ", b"line08")
    screen(b"b", b"line01")
    wait(b"q", prompt)
    screen(b"ls -l /bin | more\r", contains=b"stdin")
    wait(b"q", prompt)
    wait(b"cat /tmp/special /tmp/second > /tmp/expected; more /tmp/special /tmp/second > /tmp/copy; cmp /tmp/copy /tmp/expected && echo multi-copy-ok\r", rb"\r?\nmulti-copy-ok\r?\n")
    wait(b"more /tmp/special > /tmp/copy; cmp /tmp/copy /tmp/special && echo passthrough-ok\r", rb"\r?\npassthrough-ok\r?\n")
    wait(b"echo piped-ok | more | cat\r", rb"\r?\npiped-ok\r?\n")
    # no file and the terminal on stdin: a message, not a pager reading its own keys
    wait(b"less; echo less-rc=$?\r", rb"Missing filename[^\n]*\r?\n(.*\r?\n)*?less-rc=1")
    wait(b"more; echo more-rc=$?\r", rb"usage: more[^\n]*\r?\n(.*\r?\n)*?more-rc=1")
    wait(b"less -x /etc/motd; echo bad-rc=$?\r", rb"unknown option -x[^\n]*\r?\n(.*\r?\n)*?bad-rc=2")
    wait(b"echo dash-ok | more - | cat\r", rb"\r?\ndash-ok\r?\n")
    print("ok   more piped input, tty keys, non-tty passthrough, no file on a terminal, bad options, -")
    output = screen(b"more /tmp/unicode\r", b"A<U+200B>B<U+2028>C<U+202E>D<U+2060>E")
    assert b"\xe2\x80\x8b" not in output, output
    assert b"\x1b[2m" in output, output
    assert "КЖ".encode() in output, output
    wait(b"q", prompt)
    wait(b"mkneg\r", prompt)
    output = screen(b"more /tmp/binary\r", contains=b"<U-012C><U-0001>X")
    wait(b"q", prompt)
    print("ok   more escapes terminal-breaking code points and negative trytes")
    screen(b"less -N /tmp/pages\r", b"    1 line01", b"%")
    screen(b"\x1b[B", contains=b"    2 line02")
    screen(b"\x1b[A", contains=b"    1 line01")
    screen(b"\x1b[6~", contains=b"    9 line09")
    screen(b"\x1b[5~", contains=b"    1 line01")
    screen(b"\x1b[F", contains=b"   40 line40")
    screen(b"\x1b[H", b"    1 line01")
    screen(b"\x1b[F", contains=b"(END)")
    wait(b"?", rb"\x1b\[K\?")
    output = screen(b"needle\r", contains=b"line30 needle")
    assert b"\x1b[7mneedle" in output, output
    screen(b"n", contains=b"line20 needle")
    screen(b"N", contains=b"line30 needle")
    screen(b" ", contains=b"(END)")
    wait(b"q", prompt)
    print("ok   less -N, arrows, PgUp/PgDn, Home/End, ? and N search, highlight, stays at END")
    screen(b"less -i /tmp/pages\r", b"line01")
    wait(b"/", rb"\x1b\[K/")
    screen(b"NEEDLE\r", contains=b"line20 needle")
    wait(b"q", prompt)
    screen(b"less +/needle /tmp/pages\r", b"line20 needle")
    wait(b"q", prompt)
    screen(b"less +30 /tmp/pages\r", b"line30")
    wait(b"q", prompt)
    print("ok   less -i case-insensitive search, +/text and +N start")
    output = screen(b"less -S /tmp/special\r", b"A       B")
    assert b"TAIL" not in esc.sub(b"", output), output
    screen(b"\x1b[C")
    output = screen(b"\x1b[C")
    assert b"TAIL" in esc.sub(b"", output), output
    screen(b"\x1b[D")
    output = screen(b"\x1b[D")
    assert b"TAIL" not in esc.sub(b"", output), output
    wait(b"q", prompt)
    print("ok   less -S chops long lines, Left/Right scroll sideways")
    wait(b"(sleep 1; echo grown-one >> /tmp/grow; sleep 1; echo grown-two >> /tmp/grow) &\r", prompt)
    screen(b"less /tmp/grow\r", b"seed")
    screen(b"F", contains=b"(END)")
    wait(b"", rb"grown-one")
    wait(b"", rb"grown-two")
    wait(b"q", prompt)
    print("ok   less F follows a growing file until q")
    screen(b"check-more\r", b"line01")
    wait(b"q", rb"restore-ok.*?" + prompt)
    screen(b"check-more\r", b"line01")
    wait(b"\x03", rb"restore-ok.*?" + prompt)
    wait(b"echo cooked-after-more\r", rb"\r?\ncooked-after-more\r?\n")
    wait(b"shutdown 0\r", rb"trinix: shutdown")
    _, status = os.waitpid(pid, 0)
    pid = 0
    assert os.waitstatus_to_exitcode(status) == 0, status
    print("ok   more terminal restored after quit and ^C")
except Exception:
    with open("out/test-more.log", "wb") as stream:
        stream.write(buf)
    raise
finally:
    if pid:
        os.killpg(pid, signal.SIGKILL)
        os.waitpid(pid, 0)
    os.close(fd)
