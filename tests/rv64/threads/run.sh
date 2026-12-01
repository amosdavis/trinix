#!/bin/sh
# tests/rv64/threads/run.sh - suite rv64threads: the threads suite on riscv64 (tests/threads/run.sh)
exec sh "$(dirname "$0")/../../threads/run.sh" riscv64
