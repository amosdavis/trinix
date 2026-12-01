#!/bin/sh
# tests/openai/run.sh - TriLM 99M behind an OpenAI-compatible API
# (nn/trilm/serve.ty): the server runs inside trinix, the emulator
# forwards a free host port to it (trivm -N), and tests/openai/openai.py
# sends it the requests a client would (models, completions, chat,
# streams, a stop string, a seed, a client that leaves, errors) and
# compares every answer with the same program under CPython with the
# host's reference (tests/ty/pyrun.py, nn/trilm/tlm.py);
# tests/openai/openai_conc.py then sends many at once (interleaved streams,
# requests during a generation, keep-alive, 24 connections). Skipped
# when the model is not converted (`make trilm`).
cd "$(dirname "$0")/../.."
TLM=out/trilm/trilm99m.tlm
PY=out/trilm/venv/bin/python
if [ ! -f $TLM ] || [ ! -x $PY ]; then
    echo "ok   openai (skipped: no model (run make trilm))"
    exit 0
fi
O=out/test-openai
D=$PWD/out/test-openai.img     # absolute: the pkill below must not hit another checkout's guest
rm -rf $O
mkdir -p $O
fail=0
freeport() { python3 -I -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1])'; }
REF=$(freeport)
# the reference: serve.ty under CPython, every answer from an empty cache
$PY -u -I tests/ty/pyrun.py nn/trilm/serve.ty $REF --no-reuse > $O/ref.log 2>&1 &
ref=$!
guest=
trap 'kill $ref $guest 2>/dev/null; pkill -f "trivm.*$D" 2>/dev/null; rm -f $D $D.new' EXIT INT TERM

# the model, the system (two kernel slots) and room to build programs
TRINIX_DISK_BLOCKS=$(( $(wc -c < $TLM) / 5832 + 24000 )) sh os/mkdisk.sh $D > $O/mkdisk.log || exit 1
out/tfs ls $D /usr/share/nn | grep -q ' serve.ty$' || { echo "FAIL openai: serve.ty is not in the image"; exit 1; }
out/tfs put $D tests/lib/autologin /etc/autologin
# the guest: build the server, start it, show its pages (ps) once it
# listens and again after the last request (a 200 for that model)
printf '%s\n' 'ty -c /usr/share/nn/serve.ty -o /tmp/serve || echo BUILD""-FAILED' \
    '/tmp/serve 8080 &' \
    'while ! netstat | grep -q "[*]:8080 "; do sleep 1; done; ps | grep "serve 808[0]"; echo SERVE""-READY' \
    '?^SERVE-READY' \
    '?"GET /v1/models/mem-a" 404' 'ps | grep "serve 808[0]"; echo MEM""-A' \
    '?"GET /v1/models/mem-b" 404' 'ps | grep "serve 808[0]"; echo MEM""-B' \
    '?"GET /v1/models/trilm-99m" 200' \
    'ps | grep "serve 808[0]"; echo SERVE""-DONE' '?^SERVE-DONE' 'shutdown 0' |
    TRIVM_FORWARDS=$O/fwd timeout 1800 python3 -I tests/lib/drive.py -t 1200 -- out/trivm -n -N 0:8080 -d $D out/bios.trx > $O/console.log 2>&1 &
guest=$!
# the emulator picks the host port for -N 0:8080 and writes it to $O/fwd
i=0
while [ ! -s $O/fwd ] && [ $i -lt 600 ] && kill -0 $guest 2>/dev/null; do sleep 0.1; i=$((i + 1)); done
read PORT g < $O/fwd || { echo "FAIL openai: no port forward (console $O/console.log)"; exit 1; }
i=0
until grep -q "^SERVE-READY" $O/console.log 2>/dev/null && grep -q "OpenAI API" $O/ref.log; do
    sleep 1; i=$((i + 1))
    if [ $i -ge 900 ] || ! kill -0 $guest 2>/dev/null || ! kill -0 $ref 2>/dev/null ||
       grep -q "^BUILD-FAILED" $O/console.log; then
        echo "FAIL openai: the servers did not start (console $O/console.log, $O/ref.log)"
        exit 1
    fi
done
# ---- memory (os/lib/tygc.c, docs/TRYTON-MEMORY.md): MEMA cheap
# requests to warm up (the collector's first rounds), the pages (MEM-A),
# MEMB more, the pages again (MEM-B): they must stay within MEMSLACK
MEMA=150 MEMB=300 MEMSLACK=100
waitfor() { i=0; until tr -d '\r' < $O/console.log | grep -q "^$1"; do
    sleep 1; i=$((i + 1)); [ $i -ge 600 ] && { echo "FAIL openai memory: no $1 (console $O/console.log)"; cat $O/mem.txt
    tr -d '\r' < $O/console.log | tail -5; exit 1; }; done; }
python3 -I tests/openai/openaimem.py $PORT $MEMA mem-a > $O/mem.txt 2>&1 || fail=1
waitfor MEM-A
python3 -I tests/openai/openaimem.py $PORT $MEMB mem-b >> $O/mem.txt 2>&1 || fail=1
waitfor MEM-B
# ---- memory: end of the block (the pages are checked below)
# the last request (GET /v1/models/trilm-99m) ends the guest; sent again
# here when the checks stopped before it
printf '#n=8\n#temp=0\nThe capital of France is\n' | $PY -I tests/ty/pyrun.py nn/trilm/trilm.ty > $O/trilm.txt
{ timeout 1200 python3 -I tests/openai/openai.py $PORT $REF $O/trilm.txt &&
  timeout 1200 python3 -I tests/openai/openai_conc.py $PORT $REF; } > $O/checks.txt 2>&1 || { fail=1;
    python3 -I -c 'import sys, urllib.request; urllib.request.urlopen(sys.argv[1], timeout=300).read()' \
        http://127.0.0.1:$PORT/v1/models/trilm-99m > /dev/null 2>&1; }
cat $O/checks.txt
wait $guest
grep -q "trinix: shutdown" $O/console.log || { echo "FAIL openai: guest shutdown (console $O/console.log)"; fail=1; }
# PAGES of ps, after loading, after the memory block's two rounds and
# after the requests (2187 trytes a page)
pages=$(tr -d '\r' < $O/console.log | awk '/\/tmp\/serve 8080$/ { print $5 }' | tr '\n' ' ')
n=$(tr -d '\r' < $O/console.log | grep -c '^10.0.2.2 "')
# a chat that goes on, and a request after one with the same prompt,
# find their start in a slot's cache
tr -d '\r' < $O/console.log | grep -q 'slot [0-9]*, [1-9][0-9]* cached$' ||
    { echo "FAIL openai: no request reused a slot's cache (console $O/console.log)"; fail=1; }
# ---- memory: the pages at MEM-A and MEM-B
set -- $pages
cat $O/mem.txt
if [ $# -lt 3 ] || [ $(($3 - $2)) -gt $MEMSLACK ]; then
    echo "FAIL openai memory: the server's pages grew from ${2:-?} to ${3:-?} over $MEMB requests (limit $MEMSLACK)"; fail=1
fi
# ---- memory: end
[ $fail -eq 0 ] && echo "ok   openai (serve.ty in trinix answers as under CPython; $n requests; the process's pages: $pages(of 19683): after loading, after $MEMA and $((MEMA + MEMB)) cheap requests, at the end)"
exit $fail
