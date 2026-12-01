#!/bin/sh
# tests/arch/sameimage.sh [REV] - does the working tree build the same
# trinix as REV (default HEAD)? The check behind docs/ARCH.md's "same
# image" steps: a refactor that only moves or renames must leave every
# build output byte-identical.
#
# Both trees are copied into out/sameimage/ (REV with `git archive`, the
# working tree as its tracked and untracked, not ignored, files) and
# built from an empty out/ with `make buildkernel buildworld`. git is
# hidden from both builds (GIT_DIR), so os/kernel/version.h carries the
# same build id into procfs and sysctl on both sides. The build of REV
# is kept (out/sameimage/base-SHA) and reused by the next run.
#
# Compared: every .tas, .o, .a and .trx under out/os, out/kernel.trx,
# out/bios.trx, out/os/kernel.map and out/os/src.mk (/usr/src/Makefile,
# which names source paths: a move changes it on purpose). Prints the
# files that differ or exist on one side only; exit 0 when none does.
# Not part of `make test`: run it by hand for a refactor step.
cd "$(dirname "$0")/../.."
REV=${1:-HEAD}
J=${SAMEIMAGE_JOBS:-4}
W=out/sameimage
sha=$(git rev-parse --verify -q "$REV^{commit}") || { echo "sameimage: no commit $REV"; exit 2; }
B=$W/base-$sha
N=$W/new

build() {    # build DIR: make the trinix outputs in DIR/src
    ( cd $1/src && GIT_DIR=/nonexistent \
        ${MAKE:-make} -j$J buildkernel buildworld ) > $1/build.log 2>&1 ||
        { echo "sameimage: the build in $1 failed (log $1/build.log)"; exit 2; }
}

if [ ! -f $B/done ]; then
    rm -rf $B && mkdir -p $B/src
    git archive $sha | tar -xf - -C $B/src
    echo "building $REV ($sha) in $B"
    build $B
    touch $B/done
fi

rm -rf $N && mkdir -p $N/src
git ls-files -co --exclude-standard | while IFS= read -r f; do
    if [ -e "$f" ] || [ -L "$f" ]; then printf '%s\n' "$f"; fi
done > $N/files
tar -cf - -T $N/files | tar -xf - -C $N/src
echo "building the working tree in $N"
build $N

list() {     # list DIR: the compared outputs, relative to DIR/src/out
    ( cd $1/src/out && { find os -type f \( -name '*.tas' -o -name '*.o' -o -name '*.a' -o -name '*.trx' \)
        ls kernel.trx bios.trx os/kernel.map os/src.mk; } 2>/dev/null | sort )
}
list $B > $W/base.list
list $N > $W/new.list
same=0; diff=0
comm -23 $W/base.list $W/new.list | sed 's/^/only in base: /'
comm -13 $W/base.list $W/new.list | sed 's/^/only in new:  /'
for f in $(comm -12 $W/base.list $W/new.list); do
    if cmp -s $B/src/out/$f $N/src/out/$f; then same=$((same + 1))
    else echo "differs:      $f"; diff=$((diff + 1)); fi
done
one=$(comm -3 $W/base.list $W/new.list | wc -l | tr -d ' ')
echo "sameimage: $same files equal, $diff differ, $one on one side only"
[ $diff -eq 0 ] && [ $one -eq 0 ]
