#!/bin/sh
# Names the program offsets a crash or backtrace line logged ([port] backtrace ..., [port] crash ... at
# program offset ...). Usage: tools/symbolize.sh <program> <offset>... (Windows' image base is 0x7ff600000000,
# Linux builds link with -no-pie at 0x400000: pass BASE=0 there, the offsets are addresses).
exe=$1
shift
base=${BASE:-0x7ff600000000}
for a in "$@"; do
    printf '0x%x\n' $((a + base))
done | llvm-symbolizer --obj="$exe" | grep -v '^$' | paste - -
