#!/bin/sh
# tests/rv64/boot/run.sh - suite rv64boot: riscv64's firmware
# (os/boot/riscv64 around the shared os/boot/boot.c) boots the kernel
# from slot A or B of the binary TFS, as tests/boot checks on trivm:
# kinstall into the other slot and a trial boot that init confirms, a
# damaged slot found by its checksum, and the tries counter after a
# kernel that never comes up. (The menu is the shared code tests/boot
# drives.)
cd "$(dirname "$0")/../../.."
D=out/test-rv64boot.img
O=out/test-rv64boot
FW=out/riscv64/bios.elf
rm -rf $O
mkdir -p $O
fail=0
bad() { echo "FAIL rv64boot: $1"; fail=1; }
has() { grep -aq -- "$2" "$1" || bad "$3 (no /$2/ in $1)"; }
boot() { timeout ${2:-300} out/trivm -m rv64 --no-host-calls -d $D $FW > $O/$1.raw 2>&1; rc=$?
         sed -E 's/\x1b\[[0-9;?]*[A-Za-z]//g; s/\r//g' $O/$1.raw > $O/$1.log; return $rc; }
[ -f $FW ] || { echo "FAIL rv64boot: no $FW (make buildworld TARGET=riscv64)"; exit 1; }
MACHINE=riscv64 sh os/mkdisk.sh $D > /dev/null || exit 1
out/tfs put $D tests/lib/autologin /etc/autologin
out/tas --target=riscv64 -o $O/halt.o tests/rv64/boot/halt.tas &&
    out/tld --target=riscv64 -b 0x80000000 -e _start -o $O/halt.elf $O/halt.o || exit 1

# 1. a new disk boots slot A; kinstall writes slot B, which boots next
#    on trial and becomes good once init sees the system up
boot 1 <<'EOS'
sysctl kernel.bootslot
kinstall /boot/kernel.elf /boot/kernel.map
reboot
sysctl kernel.bootslot
grep tries /proc/bootinfo
dmesg | grep 'good start'
ls /boot
shutdown 0
EOS
has $O/1.log "riscv64 firmware" "the firmware did not start"
has $O/1.log "kernel.bootslot = A" "the first boot is not from slot A"
has $O/1.log "words in slot B, entry" "kinstall did not write slot B"
has $O/1.log "slot B: new kernel, try 1 of 3" "the firmware did not try slot B"
has $O/1.log "kernel.bootslot = B" "the boot after kinstall is not from slot B"
has $O/1.log "tries *: 1 of 3" "/proc/bootinfo shows no try"
has $O/1.log "slot B reached a good start" "slot B was not confirmed"
has $O/1.log "kernel.B.map" "kinstall did not copy the map for slot B"
out/tfs boot $D > $O/1.boot
has $O/1.boot "active B, tries 0" "slot B is not the active slot after a good start"
has $O/1.boot "slot B: .*good.*checksum ok" "slot B is not good (the host and kinstall disagree on its checksum?)"

# 2. slot B damaged: the firmware sees its checksum fail and boots slot A
startB=$(out/tfs boot $D | sed -n 's/^slot B: blocks \([0-9]*\)-.*/\1/p')
python3 -I -c "import sys
f = open(sys.argv[1], 'r+b'); f.seek(int(sys.argv[2]) * 4096 + 800); b = f.read(1)
f.seek(int(sys.argv[2]) * 4096 + 800); f.write(bytes([b[0] ^ 1]))" $D $((startB + 7))
out/tfs boot $D | grep -q "^slot B: .*checksum BAD" || bad "slot B was not damaged"
boot 2 <<'EOS'
sysctl kernel.bootslot
dmesg | grep failed
shutdown 0
EOS
has $O/2.log "slot B: checksum mismatch" "the firmware did not find the damage"
has $O/2.log "kernel.bootslot = A" "not back on slot A after the damage"
has $O/2.log "slot B failed (its checksum failed); running slot A" "no fallback message in the kernel log"
out/tfs boot $D > $O/2.boot
has $O/2.boot "active A" "slot A is not active after the damage"
has $O/2.boot "slot B: .*bad" "slot B is not marked bad"

# 3. a kernel that never comes up (it powers off at once): three tries,
#    then the firmware goes back to slot A and says so
out/tfs kernel $D $O/halt.elf > $O/3.inst
has $O/3.inst "kernel in slot B" "tfs kernel did not use slot B"
for n in 1 2 3; do
    boot 3-$n 60 < /dev/null
    [ $rc -eq 42 ] || bad "try $n: the broken kernel did not run (exit $rc)"
    has $O/3-$n.log "slot B: new kernel, try $n of 3" "try $n was not counted"
done
boot 3 <<'EOS'
grep fallback /proc/bootinfo
dmesg | grep failed
shutdown 0
EOS
has $O/3.log "slot B: 3 boots without a good start; back to slot A" "the firmware did not fall back after the tries"
has $O/3.log "slot B failed (it never reached a good start); running slot A" "no tries message in the kernel log"
has $O/3.log "fallback *: from slot B: it never reached a good start" "/proc/bootinfo: no fallback"
out/tfs fsck $D > $O/3.fsck || bad "fsck after the boots"

[ $fail -eq 0 ] && echo "ok   rv64boot (riscv64 firmware: slots A/B, kinstall and a confirmed trial boot, checksum and tries fallback)"
[ $fail -eq 0 ] && rm -rf $O $D
exit $fail
