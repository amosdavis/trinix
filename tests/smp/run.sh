#!/bin/sh
# tests/smp/run.sh [trivm|riscv64] - trinix on four harts: every hart
# runs user code, nproc says 4, and the whole system passes on them: on
# trivm the os and selfhost suites (make -j4), on riscv64 (the firmware
# starts the harts through SBI) the rv64self suite (make -j4).
cd "$(dirname "$0")/../.."
M=${1:-trivm}
case $M in
trivm) D=out/test-smp.img; emu="-c 4"; boot=out/bios.trx ;;
riscv64) D=out/test-rv64smp.img; emu="-m rv64 --no-host-calls -c 4"; boot=out/riscv64/bios.elf ;;
*) exit 2 ;;
esac
fail=0
MACHINE=$M sh os/mkdisk.sh $D >/dev/null || { echo "FAIL smp ($M): mkdisk"; exit 1; }
out/tfs put $D tests/lib/autologin /etc/autologin
got=$(timeout -s USR1 -k 10 300 out/trivm $emu -d $D $boot 2>&1 <<'EOS'
nproc
spin A 3 & spin B 3 & spin C 3 & spin D 3 & spin E 3 & spin F 3
wait
grep '^cpu[0-9]' /proc/stat
shutdown 0
EOS
)
rm -f $D $D.new
plain=$(printf '%s\n' "$got" | sed -E 's/\x1b\[[0-9;?]*[A-Za-z]//g; s/\r//g; s/^[^ ]*[$#] //')
printf '%s\n' "$plain" | grep -qx 4 || { echo "FAIL smp ($M): nproc is not 4"; fail=1; }
for h in 0 1 2 3; do
    u=$(printf '%s\n' "$plain" | awk -v c="cpu$h" '$1 == c { print $2 + $4 }')
    [ -n "$u" ] && [ "$u" -gt 0 ] || { echo "FAIL smp ($M): hart $h ran no user or system ticks ($u)"; fail=1; }
done
# the console echoes the typed "wait" into the spinners' output ("wB 2"):
# find each spinner's last line anywhere on a line
n=$(printf '%s\n' "$plain" | grep -oE '[A-F] 2$' | sort -u | wc -l | tr -d ' ')
[ "$n" -eq 6 ] || { echo "FAIL smp ($M): $n of 6 spinners finished"; fail=1; }
[ $fail -eq 0 ] || printf '%s\n' "$got" | tail -20
# the whole system on four harts
if [ $M = trivm ]; then
    TRIVM_CPUS=4 OS_IMG=out/test-os4.img sh tests/os/run.sh > out/test-smp-os.log 2>&1 ||
        { echo "FAIL smp: os suite at 4 harts"; grep FAIL out/test-smp-os.log | head; fail=1; }
    TRIVM_CPUS=4 MAKEJ=-j4 SELF_IMG=out/test-self4.img sh tests/self/run.sh > out/test-smp-self.log 2>&1 ||
        { echo "FAIL smp: selfhost at 4 harts"; grep FAIL out/test-smp-self.log | head; fail=1; }
    [ $fail -eq 0 ] && echo "ok   smp (4 harts all run code; os and selfhost (make -j4) suites pass on 4 harts)"
else
    TRIVM_CPUS=4 MAKEJ=-j4 SELF_IMG=out/test-rv64smp-self.img SELF_OUT=out/test-rv64smp-self \
        sh tests/rv64/self/run.sh > out/test-rv64smp-self.log 2>&1 ||
        { echo "FAIL rv64smp: rv64self at 4 harts"; grep FAIL out/test-rv64smp-self.log | head; fail=1; }
    [ $fail -eq 0 ] && echo "ok   rv64smp (4 harts started through SBI all run code; rv64self (make -j4) passes on 4 harts)"
fi
exit $fail
