#!/usr/bin/env python3
"""pkg/mkmirror.py [--machine M] [--release R] [OUT [RECIPES]] - build the package
mirror (docs/PKG.md), for every machine or only M.

For each recipe in pkg/recipes and each machine it names, take the
built files (make buildworld for that machine built them), make the
package file, name it by its hash, and write the release's index for
that machine, signed. OUT is out/mirror by default:

    OUT/releases/RELEASE/MACHINE/index      (and index.sig)
    OUT/files/HASH.tpk

Files are only added. An index is rewritten only when what it lists
changes, and then its serial grows by one. The signing key is
out/pkg-key (32 random bytes in hex, made on the first run; its public
half is out/pkg-key.pub, which install.sh puts into the image's
/usr/share/pkg/keys). The release is os/release, or --release R (a new
release's set, before os/release moves to it).

A file's contents travel in their byte view: on riscv64 the built
file's bytes; on trivm what `tfs tbytes` gives, the file as trinix
holds it (a program's words as trytes) in <tbytes.h>'s mapping, which
pkg turns back into trytes when it installs (tryton.tbytes_write).
"""
import fcntl
import gzip
import hashlib
import io
import os
import re
import subprocess
import sys
import tarfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "pkg"))
sys.path.insert(0, os.path.join(ROOT, "tests", "ty"))
import ed25519          # noqa: E402
import mirrorpage       # noqa: E402
from tryton import b27encode   # noqa: E402

MACHINES = {"trivm": ("out/os", "trx"), "riscv64": ("out/riscv64", "elf")}


def die(msg):
    sys.exit("mkmirror: " + msg)


def read_recipe(path):
    """key = value lines; file, dir and link may repeat"""
    r = {"file": [], "dir": [], "link": []}
    for n, line in enumerate(open(path, encoding="utf-8"), 1):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        if "=" not in line:
            die(f"{path}:{n}: not key = value")
        k, v = (s.strip() for s in line.split("=", 1))
        if k in ("file", "dir", "link"):
            r[k].append(v.split())
        else:
            r[k] = v
    for k in ("name", "version", "revision", "summary", "license", "machines"):
        if not r.get(k):
            die(f"{path}: no {k}")
    for k in ("name", "version", "revision"):     # what pkg takes (good_name in pkg.ty)
        if not re.fullmatch(r"[0-9A-Za-z][0-9A-Za-z+._-]*", r[k]) or ".." in r[k]:
            die(f"{path}: a {k} pkg would refuse: letters, digits and + - . _ only")
    # store names are VERSION-REVISION-HHHHHHHH and TFS names 23 characters at most
    if len(r["version"]) + 1 + len(r["revision"]) > 14 or len(r["name"]) > 21:
        die(f"{path}: name or version-revision too long for the store's directory names")
    return r


def for_machine(words, machine, n_fixed):
    """the words of a file/dir/link line, if the line is for this machine"""
    if len(words) > n_fixed and machine not in words[n_fixed:]:
        return None
    return words[:n_fixed]


def byte_view(path, machine):
    if machine == "riscv64":
        return open(path, "rb").read()
    r = subprocess.run([os.path.join(ROOT, "out", "tfs"), "tbytes", path], capture_output=True)
    if r.returncode:
        die(f"tfs tbytes {path}: {r.stderr.decode().strip()}")
    return r.stdout


def collect(rec, machine):
    """(path in the package, contents, mode) for each file, sorted"""
    build, ext = MACHINES[machine]
    out = {}

    def add(dest, src):
        if not os.path.isfile(src):
            die(f"{rec['name']} ({machine}): no {src} (make buildworld TARGET={machine})")
        if dest.startswith("/") or ".." in dest.split("/") or " " in dest:
            die(f"{rec['name']}: a bad path {dest}")
        mode = 0o755 if dest.startswith("bin/") else 0o644
        out[dest] = (byte_view(src, machine), mode)

    for words in rec["file"]:
        w = for_machine(words, machine, 2)
        if w:
            add(w[0], os.path.join(ROOT, w[1].replace("{build}", build).replace("{x}", ext)))
    for words in rec["dir"]:
        w = for_machine(words, machine, 2)
        if w:
            src = os.path.join(ROOT, w[1])
            for name in sorted(os.listdir(src)):
                if os.path.isfile(os.path.join(src, name)) and not name.startswith("."):
                    add(w[0] + "/" + name, os.path.join(src, name))
    return sorted((d, c, m) for d, (c, m) in out.items())


def b27(data):
    return b27encode(hashlib.sha256(data).digest())


def links(rec, machine):
    return [w[0] for w in (for_machine(x, machine, 1) for x in rec["link"]) if w]


def manifest(rec, machine, release, files):
    lines = ["trinix-package 1",
             "name " + rec["name"],
             "version " + rec["version"] + "-" + rec["revision"],
             "machine " + machine,
             "release " + release,
             "summary " + rec["summary"],
             "license " + rec["license"],
             "depends " + rec.get("depends", "")]
    lines += ["link " + l for l in links(rec, machine)]
    lines += [f"file {mode:o} {b27(data)} {len(data)} {dest}" for dest, data, mode in files]
    return ("\n".join(lines) + "\n").encode("utf-8")


def package(rec, machine, release):
    files = collect(rec, machine)
    if not files:
        return None
    tar = io.BytesIO()
    with tarfile.open(fileobj=tar, mode="w", format=tarfile.USTAR_FORMAT) as t:
        def member(name, data, mode):
            info = tarfile.TarInfo(name)
            info.size = len(data)
            info.mode = mode
            info.mtime = 0
            info.uid = info.gid = 0
            info.uname = info.gname = ""
            t.addfile(info, io.BytesIO(data))
        member("+MANIFEST", manifest(rec, machine, release, files), 0o644)
        for dest, data, mode in files:
            member("root/" + dest, data, mode)
    tpk = gzip.compress(tar.getvalue(), compresslevel=9, mtime=0)
    return tpk, sum(len(d) for _, d, _ in files)


def index_text(release, machine, serial, entries):
    lines = ["trinix-index 1", "release " + release, "machine " + machine, f"serial {serial}"]
    for e in entries:
        lines += ["package " + e["name"], "version " + e["version"], "summary " + e["summary"],
                  "license " + e["license"], "depends " + e["depends"],
                  f"file {e['hash']} {e['size']}", f"size {e['isize']}", "end"]
    return "\n".join(lines) + "\n"


def key():
    sk_path = os.path.join(ROOT, "out", "pkg-key")
    if not os.path.exists(sk_path):
        os.makedirs(os.path.dirname(sk_path), exist_ok=True)
        fd = os.open(sk_path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        os.write(fd, (os.urandom(32).hex() + "\n").encode())
        os.close(fd)
    sk = bytes.fromhex(open(sk_path).read().strip())
    pub = ed25519.public_key(sk)
    with open(sk_path + ".pub", "w") as f:
        f.write(pub.hex() + "\n")
    return sk


def main():
    args = sys.argv[1:]
    machines = list(MACHINES)
    release = open(os.path.join(ROOT, "os", "release")).read().strip()
    while args[:1] in (["--machine"], ["--release"]) and len(args) >= 2:
        if args[0] == "--machine":
            if args[1] not in MACHINES:
                die("no machine " + args[1])
            machines = [args[1]]
        else:
            release = args[1]
        args = args[2:]
    if not re.fullmatch(r"[0-9A-Za-z][0-9A-Za-z.+_-]{0,20}", release) or ".." in release:
        die("a bad release name " + release)
    out = args[0] if len(args) > 0 else os.path.join(ROOT, "out", "mirror")
    rdir = args[1] if len(args) > 1 else os.path.join(ROOT, "pkg", "recipes")
    recipes = [read_recipe(os.path.join(rdir, f)) for f in sorted(os.listdir(rdir)) if f.endswith(".recipe")]
    sk = key()
    os.makedirs(os.path.join(out, "files"), exist_ok=True)
    # one publisher at a time: a serial is read, raised and signed under
    # this lock, so two runs never sign different indexes with one serial
    lockf = open(os.path.join(out, ".lock"), "w")
    fcntl.flock(lockf, fcntl.LOCK_EX)
    for machine in machines:
        entries = []
        for rec in recipes:
            if machine not in rec["machines"].split():
                continue
            built = package(rec, machine, release)
            if not built:
                continue
            tpk, isize = built
            h = b27(tpk)
            path = os.path.join(out, "files", h + ".tpk")
            if not os.path.exists(path):
                tmp = f"{path}.{os.getpid()}.tmp"     # several builds may run at once
                with open(tmp, "wb") as f:
                    f.write(tpk)
                os.rename(tmp, path)
            entries.append({"name": rec["name"], "version": rec["version"] + "-" + rec["revision"],
                            "summary": rec["summary"], "license": rec["license"],
                            "depends": rec.get("depends", ""), "hash": h, "size": len(tpk), "isize": isize})
        d = os.path.join(out, "releases", release, machine)
        os.makedirs(d, exist_ok=True)
        ipath = os.path.join(d, "index")
        serial = 1
        if os.path.exists(ipath):
            old = open(ipath, encoding="utf-8").read()
            oserial = int(old.split("\n")[3].split()[1])
            if old == index_text(release, machine, oserial, entries):
                sig = ed25519.sign(sk, old.encode("utf-8")).hex() + "\n"
                if not os.path.exists(ipath + ".sig") or open(ipath + ".sig").read() != sig:
                    tmp = f"{ipath}.sig.{os.getpid()}.tmp"     # a run that stopped between the two renames
                    with open(tmp, "w") as f:
                        f.write(sig)
                    os.rename(tmp, ipath + ".sig")
                print(f"mkmirror: {release}/{machine}: {len(entries)} packages, unchanged (serial {oserial})")
                continue
            serial = oserial + 1
        text = index_text(release, machine, serial, entries).encode("utf-8")
        tmp = f".{os.getpid()}.tmp"
        with open(ipath + ".sig" + tmp, "w") as f:          # the index's signature, then the index:
            f.write(ed25519.sign(sk, text).hex() + "\n")     # both renamed in place, the index last
        with open(ipath + tmp, "wb") as f:
            f.write(text)
        os.rename(ipath + ".sig" + tmp, ipath + ".sig")
        os.rename(ipath + tmp, ipath)
        print(f"mkmirror: {release}/{machine}: {len(entries)} packages, serial {serial}")
    mirrorpage.write(out, ed25519.public_key(sk).hex())   # the front page: what the mirror has now


if __name__ == "__main__":
    main()
