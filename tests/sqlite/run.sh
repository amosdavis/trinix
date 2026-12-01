#!/bin/sh
# tests/sqlite/run.sh - suite sqlite: the sqlite3 shell (ports/sqlite) in
# trinix runs SQL scripts on a database file, a second process opens it
# again, and the output equals the host's sqlite3 byte for byte; the
# file itself goes back to the host, whose sqlite3 finds it intact and
# dumps the same text as from its own. The host's sqlite3 is
# out/sqlite3-host, ports/sqlite built for the host (make test builds
# it): the same version as trinix's, whatever the host has installed.
cd "$(dirname "$0")/../.."
HSQ=out/sqlite3-host
[ -x $HSQ ] || { echo "FAIL sqlite: no $HSQ (make $HSQ)"; exit 1; }
fail=0
D=out/test-sqlite.img
W=out/test-sqlite
rm -rf $W && mkdir -p $W
sh os/mkdisk.sh $D >/dev/null
out/tfs put $D tests/lib/autologin /etc/autologin
for s in 1-create 2-reopen; do
    out/tfs put $D tests/sqlite/$s.sql /tmp/$s.sql
    # the host's run: the reference
    $HSQ $W/host.db < tests/sqlite/$s.sql > $W/$s.want 2>&1
done
timeout 1500 python3 -I tests/lib/drive.py -t 1400 -- out/trivm -d $D out/bios.trx > $W/console.log 2>&1 <<'EOS'
sqlite3 /tmp/t.db < /tmp/1-create.sql > /tmp/1-create.out 2>&1; echo rc1=$?
sqlite3 /tmp/t.db < /tmp/2-reopen.sql > /tmp/2-reopen.out 2>&1; echo rc2=$?
echo sqlite-done
shutdown 0
EOS
grep -q "rc1=0" $W/console.log && grep -q "rc2=0" $W/console.log ||
    { echo "FAIL sqlite: sqlite3 exited badly (console $W/console.log)"; fail=1; }
for s in 1-create 2-reopen; do
    out/tfs cat $D /tmp/$s.out > $W/$s.got
    if cmp -s $W/$s.got $W/$s.want; then
        echo "ok   sqlite $s: $(wc -l < $W/$s.want | tr -d ' ') lines as the host's sqlite3 prints them"
    else
        echo "FAIL sqlite $s: differs from the host's sqlite3"; diff $W/$s.got $W/$s.want | head -20; fail=1
    fi
done
# the database file trinix wrote, read by the host
out/tfs getb $D /tmp/t.db $W/t.db
if [ "$($HSQ $W/t.db 'pragma integrity_check;')" = ok ] &&
   $HSQ $W/t.db .dump > $W/trinix.dump && $HSQ $W/host.db .dump > $W/host.dump && cmp -s $W/trinix.dump $W/host.dump; then
    echo "ok   sqlite file: the host's sqlite3 reads trinix's database, intact, the same .dump"
else
    echo "FAIL sqlite file: the host's sqlite3 and trinix's database"; diff $W/trinix.dump $W/host.dump | head; fail=1
fi
[ $fail -eq 0 ] && echo "ok   sqlite (SQL in trinix equals the host's sqlite3; the file format is SQLite's)"
exit $fail
