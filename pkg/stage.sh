#!/bin/sh
# pkg/stage.sh IMG MACHINE RELEASE - the default packages (pkg/default)
# onto a disk image, for os/install.sh (docs/PKG.md "Default packages").
#
# pkg.ty runs under the host's python3 (tests/ty/tryton.py is its tryton
# module) with --root a staging tree of its own (images are made in
# parallel by the tests) and the local mirror
# out/mirror (make mirror), exactly as `pkg update; pkg install ...`
# would run inside trinix; then the staging tree's /pkg goes into the
# image: the store's files in their byte view (tfs puttb: trytes again
# on trivm), the database as bytes (tfs putb: SQLite's file is one
# byte per tryte), the links as links. Without out/mirror it does
# nothing and says so.
IMG=$1 MACHINE=$2 RELEASE=$3
T=out/tfs
MIRROR=$PWD/out/mirror
if [ ! -f $MIRROR/releases/$RELEASE/$MACHINE/index ] || [ ! -f out/pkg-key.pub ]; then
    echo "pkg/stage.sh: no out/mirror for $RELEASE/$MACHINE (make mirror): no default packages"
    exit 0
fi
S=$(mktemp -d $PWD/out/pkgstage.XXXXXX) || exit 1
trap 'rm -rf $S $S.log $S.mark' EXIT
mkdir -p $S/usr/share/pkg/keys $S/usr/lib $S/etc
cp out/pkg-key.pub $S/usr/share/pkg/keys/${TRINIX_PKG_KEY_NAME:-dev}.pub
printf 'VERSION_ID=%s\nTRINIX_MACHINE=%s\n' $RELEASE $MACHINE > $S/usr/lib/os-release
pkg() { PYTHONPATH=$PWD/tests/ty python3 pkg/pkg.ty --root $S --mirror file:$MIRROR/ "$@"; }
pkg update > $S.log 2>&1 && pkg install $(grep -v '^#' pkg/default) >> $S.log 2>&1 ||
    { echo "pkg/stage.sh: pkg failed:"; cat $S.log; exit 1; }
put_file() {   # put_file HOSTFILE PATH: byte view or bytes, as above
    case $2 in
    /pkg/db/*) $T putb $IMG "$1" "$2" ;;
    *) if [ $MACHINE = trivm ]; then $T puttb $IMG "$1" "$2"; else $T putb $IMG "$1" "$2"; fi ;;
    esac
}
# no pipes into loops (a failure there would end only the subshell);
# the database goes last, so an image that filled up never has a
# database that names files it lacks, and /pkg/db/staged says "done"
# only after it (install.sh stages again on "started")
for d in $(cd $S && find pkg -type d | sort); do $T mkdir $IMG /$d > /dev/null || exit 1; done
echo started > $S.mark                 # /pkg/db/staged: "done" only once all is in
$T put $IMG $S.mark /pkg/db/staged > /dev/null || exit 1
for f in $(cd $S && find pkg -type f ! -path 'pkg/db/*' | sort) $(cd $S && find pkg/db -type f | sort); do
    put_file $S/$f /$f > /dev/null || { echo "pkg/stage.sh: could not write /$f"; exit 1; }
    # the mode: GNU stat -c first (on Linux `stat -f` is the file system's
    # status and succeeds), BSD stat -f on macOS
    $T chmod $IMG $(stat -c %a $S/$f 2>/dev/null || stat -f %Lp $S/$f) /$f || exit 1
done
for l in $(cd $S && find pkg -type l | sort); do $T symlink $IMG "$(readlink $S/$l)" /$l || exit 1; done
echo done > $S.mark
$T put $IMG $S.mark /pkg/db/staged > /dev/null || exit 1
echo "pkg/stage.sh: $(grep -v '^#' pkg/default | tr '\n' ' ')installed"
