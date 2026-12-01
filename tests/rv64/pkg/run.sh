#!/bin/sh
# tests/rv64/pkg/run.sh - suite rv64pkg: the pkg suite on riscv64 (tests/pkg/run.sh)
exec sh "$(dirname "$0")/../../pkg/run.sh" riscv64
