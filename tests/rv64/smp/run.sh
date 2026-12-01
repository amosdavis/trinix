#!/bin/sh
# tests/rv64/smp/run.sh - suite rv64smp: the smp suite on riscv64 (tests/smp/run.sh)
exec sh "$(dirname "$0")/../../smp/run.sh" riscv64
