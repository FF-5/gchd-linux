#!/bin/bash
# Fuzz the driver's transport-stream parser (gchd_ts(), gchd_ts_out(), the
# frame buffer) in user space with libFuzzer, AddressSanitizer and
# UndefinedBehaviorSanitizer.
#
#   tools/fuzz/run.sh REPO [SECONDS] [small|full]
#
# stream.c of the checkout REPO, with ts.c appended, is preprocessed by
# kbuild (kernel headers needed) and the result compiled with clang; mock.c holds
# the few kernel functions the parser calls, every other kernel symbol is a
# stub that aborts (a call into one is reported as a crash). "small" (the
# default) builds with a 64 KiB frame limit, 4 frames and 128 KiB in the
# frame buffer, so that the limits are reached with short inputs; "full"
# keeps the driver's sizes. Needs clang with libFuzzer
# (libclang-rt-18-dev on Ubuntu 24.04). The corpus and crash files stay in
# the printed work directory.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$1" && pwd) SECS=${2:-60} SIZE=${3:-small}
K=${KSRC:-$(ls -d /usr/src/linux-headers-*-generic | head -1)}
W=$(mktemp -d)
cp -r "$REPO/src/driver" "$W/src"
rm -f "$W"/src/*.o "$W"/src/.*.cmd "$W"/src/*.ko "$W"/src/*.mod*
if [ "$SIZE" = small ]; then
	sed -i -e 's/^#define GCHD_MAX_FRAME .*/#define GCHD_MAX_FRAME (64U * 1024U)/' \
	       -e 's/^#define GCHD_RING_FRAMES .*/#define GCHD_RING_FRAMES 4/' \
	       -e 's/^#define GCHD_RING_BYTES .*/#define GCHD_RING_BYTES (128ULL * 1024ULL)/' \
	       "$W/src/elgato_gchd.h"
fi
cat "$HERE/ts.c" >> "$W/src/stream.c"
make -s -C "$K" M="$W/src" stream.i >/dev/null 2>&1
cp "$W/src/stream.i" "$W/fuzz.i"
CF="-g -O1 -w -fsanitize=fuzzer,address,undefined -mllvm -asan-globals=0 -fno-sanitize-recover=undefined -fno-stack-protector -fcf-protection=none -mno-red-zone"
# shellcheck disable=SC2086 # CF holds several options
clang $CF -c -x cpp-output -o "$W/fuzz.o" "$W/fuzz.i"
clang -g -O1 -w -c -o "$W/mock.o" "$HERE/mock.c"
# Every other undefined kernel symbol: a stub that aborts.
nm -u "$W/fuzz.o" | awk '{print $2}' | grep -v '^__\(asan\|ubsan\|sanitizer\|sancov\|start_\|stop_\)' |
	grep -vx -f <(nm --defined-only "$W/mock.o" | awk '{print $3}') |
	grep -v '^\(LLVMFuzzer\|mem\|str\|abort\|__stack_chk\)' |
	awk '{printf "void %s(void) { __builtin_trap(); }\n", $1}' > "$W/stubs.c"
clang -g -O1 -w -c -o "$W/stubs.o" "$W/stubs.c"
clang -fsanitize=fuzzer,address,undefined -o "$W/fuzz" "$W/fuzz.o" "$W/mock.o" "$W/stubs.o"
mkdir -p "$W/corpus"
printf '\x00\x1a\x01\x47\x00\x00\x10' > "$W/corpus/h264"
printf '\x01\x1a\x01\x47\x40\x00\x10' > "$W/corpus/ts"
cd "$W"
./fuzz -max_total_time="$SECS" -max_len=200000 -print_final_stats=1 corpus 2>&1 | tail -15
echo "work files: $W"
