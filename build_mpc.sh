#!/bin/sh
# Compile MPCSeq pour la MPC Live (ARM 32 bits, Linux, glibc 2.39) avec le compilateur Zig.
set -e
cd "$(dirname "$0")"
# Zig 0.17.1 (ziglang.org), dans toolchain/ ou ailleurs : ZIG=/chemin/vers/zig ./build_mpc.sh
ZIG=${ZIG:-toolchain/zig-aarch64-macos-0.17.1/zig}
FLAGS="-target arm-linux-gnueabihf.2.39 -mcpu=cortex_a17 -std=c++17 -O2 -s -Wall -Wextra -DJOSSLINK_DATE=$(date +%d/%m/%Y)"
mkdir -p build/mpc
"$ZIG" c++ $FLAGS -o build/mpc/mpcseq platform/mpc/main.cpp core/*.cpp -lpthread -ldl
echo "OK : build/mpc/mpcseq"
