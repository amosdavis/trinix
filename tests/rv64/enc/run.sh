#!/bin/sh
# tests/rv64/enc/run.sh - suite rv64enc: tas's riscv64 encodings against the
# official riscv-opcodes table (docs/TOOLCHAIN-TARGETS-PLAN.md §5.2).
#
# riscv-opcodes (https://github.com/riscv/riscv-opcodes, BSD-3-Clause,
# copyright RISC-V International) is fetched at the pinned commit below
# into out/rv64/riscv-opcodes, with its LICENSE, and kept there for the
# next run; it is never committed here. Without network on a first run
# the suite skips.
cd "$(dirname "$0")/../../.."
REV=0a7bd769454e40675f3920edd71b02bb016a3c8d
D=out/rv64/riscv-opcodes
if [ "$(cat $D/.rev 2>/dev/null)" != "$REV" ]; then
    rm -rf $D && mkdir -p $D
    if ! (cd $D && git init -q && git fetch -q --depth 1 https://github.com/riscv/riscv-opcodes $REV &&
          git checkout -q FETCH_HEAD) 2>/dev/null; then
        echo "skip rv64enc (cannot fetch riscv-opcodes $REV)"
        rm -rf $D
        exit 0
    fi
    echo $REV > $D/.rev
fi
python3 -I tests/rv64/enc/opcodes.py $D out/tas out/rv64/enc
