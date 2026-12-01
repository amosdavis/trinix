#!/bin/sh
# Exercise dropbear over the RV64 emulator's port forwarding.
exec sh "$(dirname "$0")/../../ssh/run.sh" riscv64
