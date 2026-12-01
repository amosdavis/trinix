#!/bin/sh
# tests/pkg/host.sh - pkg's bookkeeping under the host's python3 (the
# same pkg.ty, tests/ty/tryton.py as its tryton module) against a mirror
# of its own built from changed recipes: dependencies kept by what is
# installed (not by the latest index), a link that would sit inside
# another package's refused, an upgrade that renames a link, a new
# release that takes over what the old one had asked for, the lock,
# gc. tests/pkg/run.sh runs it before booting trinix.
cd "$(dirname "$0")/../.."
O=out/test-pkghost
rm -rf $O
mkdir -p $O/recipes $O/root/usr/share/pkg/keys $O/root/usr/lib $O/root/etc
[ -f out/pkg-key.pub ] || { echo "FAIL pkghost: no out/pkg-key.pub (make mirror)"; exit 1; }
cp out/pkg-key.pub $O/root/usr/share/pkg/keys/dev.pub
printf 'VERSION_ID=1.0\nTRINIX_MACHINE=trivm\n' > $O/root/usr/lib/os-release
fail=0
ok() { echo "ok   pkghost: $1"; }
bad() { echo "FAIL pkghost: $1"; fail=1; }
mirror() {     # mirror RELEASE: the recipes in $O/recipes, for trivm
    python3 pkg/mkmirror.py --machine trivm --release $1 $O/mirror $O/recipes > $O/mkmirror.log 2>&1 ||
        { bad "mkmirror"; cat $O/mkmirror.log; exit 1; }
}
pkg() {        # pkg RELEASE ARGS...: its output in $O/out, its status returned
    r=$1; shift
    PYTHONPATH=$PWD/tests/ty python3 pkg/pkg.ty --root $O/root --release $r --mirror file:$PWD/$O/mirror/ "$@" > $O/out 2>&1
}
has() { grep -q -- "$1" $O/out; }
link() { readlink $O/root/pkg/profiles/$1; }

# hello depends on fortune
cp pkg/recipes/fortune.recipe pkg/recipes/hello.recipe pkg/recipes/kilo.recipe $O/recipes/
sed 's/^depends =.*/depends = fortune/' pkg/recipes/hello.recipe > $O/recipes/hello.recipe
mirror 1.0
pkg 1.0 update && pkg 1.0 install hello && has "installed fortune" && has "installed hello" &&
    [ -L $O/root/pkg/profiles/1.0/bin/fortune ] && ok "a dependency comes first" || { bad "install with a dependency"; cat $O/out; }
pkg 1.0 list; has "^fortune 1.0-1 (dependency)$" && ok "and is marked as one" || { bad "dependency mark"; cat $O/out; }
# the next index drops the dependency; installed hello still needs it
sed 's/^depends =.*/depends =/; s/^revision = 1$/revision = 2/' pkg/recipes/hello.recipe > $O/recipes/hello.recipe
mirror 1.0
pkg 1.0 update
pkg 1.0 remove fortune; has "hello needs fortune" && ok "remove keeps what an installed package needs" || { bad "remove used the index's depends"; cat $O/out; }
pkg 1.0 autoremove; [ -L $O/root/pkg/profiles/1.0/bin/fortune ] && ok "so does autoremove" || { bad "autoremove took fortune"; cat $O/out; }
# upgrade: hello 1.0-2 needs nothing, fortune stays a dependency and goes with autoremove
pkg 1.0 upgrade && has "installed hello 1.0-2" && ok "upgrade" || { bad "upgrade"; cat $O/out; }
pkg 1.0 list; has "^fortune 1.0-1 (dependency)$" && ok "an upgrade keeps the dependency mark" || { bad "mark lost"; cat $O/out; }
pkg 1.0 autoremove && has "removed fortune" && [ ! -e $O/root/pkg/profiles/1.0/bin/fortune ] &&
    ok "autoremove after the upgrade" || { bad "autoremove"; cat $O/out; }
# a package whose link would sit inside fortune's share/fortune
pkg 1.0 install fortune
sed 's/^name = .*/name = clash/; s/^link = share\/fortune$/link = share\/fortune\/sayings/; /^link = bin/d' \
    pkg/recipes/fortune.recipe > $O/recipes/clash.recipe
mirror 1.0
pkg 1.0 update
pkg 1.0 install clash; [ $? -ne 0 ] && has "collides with share/fortune of fortune" &&
    ok "a link inside another package's is refused" || { bad "nested link taken"; cat $O/out; }
f=$(ls -d $O/root/pkg/store/fortune/*/share/fortune/sayings)
[ -f "$f" ] && [ ! -L "$f" ] || bad "clash wrote into fortune's store"
rm $O/recipes/clash.recipe
# kilo's link renamed in its next revision: the old one goes
sed 's/^revision = 1$/revision = 2/; s/^file = bin\/kilo /file = bin\/kilo2 /; s/^link = bin\/kilo$/link = bin\/kilo2/' \
    pkg/recipes/kilo.recipe > $O/recipes/kilo.recipe.new
pkg 1.0 install kilo
mv $O/recipes/kilo.recipe.new $O/recipes/kilo.recipe
mirror 1.0
pkg 1.0 update && pkg 1.0 upgrade && [ -L $O/root/pkg/profiles/1.0/bin/kilo2 ] && [ ! -e $O/root/pkg/profiles/1.0/bin/kilo ] &&
    ok "an upgrade drops the links the new version lacks" || { bad "stale link"; ls -l $O/root/pkg/profiles/1.0/bin; cat $O/out; }
# a package whose own links overlap
sed 's/^name = .*/name = twins/; /^link = bin/d; s/^link = share\/fortune$/link = share\/twins/' \
    pkg/recipes/fortune.recipe > $O/recipes/twins.recipe
echo 'link = share/twins/sayings' >> $O/recipes/twins.recipe
sed -i.bak 's/^file = share\/fortune\//file = share\/twins\//; s/^file = bin\/fortune /file = bin\/twins /' $O/recipes/twins.recipe
mirror 1.0
pkg 1.0 update
pkg 1.0 install twins; [ $? -ne 0 ] && has "the links share/twins and share/twins/sayings overlap" &&
    ok "a package's own links may not overlap" || { bad "overlapping links taken"; cat $O/out; }
rm $O/recipes/twins.recipe $O/recipes/twins.recipe.bak
# a link that becomes its parent: share/fortune/sayings, then share/fortune
sed 's/^revision = 1$/revision = 3/; s/^link = share\/fortune$/link = share\/fortune\/sayings/' \
    pkg/recipes/fortune.recipe > $O/recipes/fortune.recipe
mirror 1.0
pkg 1.0 update && pkg 1.0 upgrade && [ -L $O/root/pkg/profiles/1.0/share/fortune/sayings ] || { bad "nested link"; cat $O/out; }
sed 's/^revision = 1$/revision = 4/' pkg/recipes/fortune.recipe > $O/recipes/fortune.recipe
mirror 1.0
pkg 1.0 update && pkg 1.0 upgrade && [ -L $O/root/pkg/profiles/1.0/share/fortune ] &&
    ok "a link can take the place of the directory its old one was in" || { bad "link over a directory"; cat $O/out; }
# release 1.10 after 1.9 after 1.0: 1.10 takes over 1.9's set, not 1.0's
mirror 1.9; mirror 1.10
printf 'VERSION_ID=1.9\nTRINIX_MACHINE=trivm\n' > $O/root/usr/lib/os-release
pkg 1.9 boot && pkg 1.9 update && pkg 1.9 upgrade && has "from release 1.0: fortune hello kilo" &&
    ok "a new release takes the old one's packages" || { bad "migration 1.0 -> 1.9"; cat $O/out; }
pkg 1.9 remove kilo
pkg 1.10 boot && pkg 1.10 update && pkg 1.10 upgrade && has "from release 1.9: fortune hello$" &&
    ok "from the release that ran last, not the last by name" || { bad "migration 1.9 -> 1.10"; cat $O/out; }
[ "$(readlink $O/root/pkg/bin)" = profiles/1.10/bin ] && ok "/pkg/bin follows the running release" || bad "/pkg/bin"
pkg 1.0 boot && [ "$(readlink $O/root/pkg/bin)" = profiles/1.0/bin ] && [ -L $O/root/pkg/profiles/1.0/bin/kilo2 ] &&
    ok "booting the old base again: its packages are there" || bad "fallback to 1.0"
# a crash between the record and the links: boot repairs the profile
rm $O/root/pkg/profiles/1.0/bin/hello
pkg 1.0 boot && [ -L $O/root/pkg/profiles/1.0/bin/hello ] && ok "boot remakes a missing link" || bad "boot repair"
# the lock of a running pkg (a python, as pkg.ty on a host is one)
python3 -c 'import time; time.sleep(120)' & live=$!     # the python itself: $! of a timeout would be the timeout
mkdir $O/root/pkg/db/lock && echo $live > $O/root/pkg/db/lock/pid
pkg 1.0 install hello; [ $? -ne 0 ] && has "another pkg is running" && ok "one pkg at a time" || { bad "lock"; cat $O/out; }
kill $live 2>/dev/null; wait $live 2>/dev/null
rm -r $O/root/pkg/db/lock
# a lock without a pid is being made: left alone, except by pkg boot
mkdir $O/root/pkg/db/lock
pkg 1.0 install hello; [ $? -ne 0 ] && has "another pkg is running" || { bad "a lock being made was taken"; cat $O/out; }
pkg 1.0 boot && [ ! -d $O/root/pkg/db/lock ] && ok "pkg boot clears a lock left by a crash" || { bad "boot and the lock"; cat $O/out; }
pkg 1.0 list && [ ! -d $O/root/pkg/db/lock ] && ok "the lock goes when pkg ends" || bad "lock left behind"
# two at once: both records go in one transaction
pkg 1.0 remove hello kilo && has "removed hello" && has "removed kilo" && [ ! -e $O/root/pkg/profiles/1.0/bin/hello ] &&
    ok "remove two at once" || { bad "remove two"; cat $O/out; }
# a crashed install's leftovers and a store no record names
mkdir -p $O/root/pkg/store/hello/.new-x $O/root/pkg/store/ghost/1-y
pkg 1.0 gc && [ ! -e $O/root/pkg/store/hello/.new-x ] && [ ! -e $O/root/pkg/store/ghost ] &&
    ok "gc removes what no record names" || { bad "gc"; cat $O/out; }
# a mirror that signs other contents under the serial already known
mirror 2.0
pkg 2.0 update
rm -r $O/mirror/releases/2.0
sed 's/^summary = .*/summary = changed/' pkg/recipes/fortune.recipe > $O/recipes/fortune.recipe
mirror 2.0
pkg 2.0 update; [ $? -ne 0 ] && has "has the known serial (1) but other contents" &&
    ok "the same serial with other contents is refused" || { bad "same serial taken"; cat $O/out; }
[ $fail -eq 0 ] && rm -rf $O
exit $fail
