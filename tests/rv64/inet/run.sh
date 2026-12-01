#!/bin/sh
# Exercise the built-in IPv4 stack and the RV64 Ethernet adapter.
exec sh "$(dirname "$0")/../../inet/run.sh" riscv64
