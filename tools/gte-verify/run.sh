#!/usr/bin/env bash
# Builds and runs the GTE differential harnesses (README.md).
#
#   tools/gte-verify/run.sh gtecs  <verditeST checkout> [N] [compat [fast]]
#       port/gte's GTE commands vs verditeST's Gte.cs. N vectors per command and distribution
#       (default 100000). compat builds the C GTE with -DSTGTE_COMPAT_FINAL_SUM; fast turns on
#       Gte.cs's fast lighting path.
#   tools/gte-verify/run.sh libgte <verditeST checkout> <ST.EXE> <VS.EXE> [N] [NR] [prefix]
#       port/gte's LIBGTE vs the retail routines in your own ST.EXE/VS.EXE, interpreted.
#
# Needs clang (or CC=gcc) and the .NET 10 SDK. Output goes to tools/gte-verify/out (GTE_VERIFY_OUT).
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${GTE_VERIFY_OUT:-$here/out}
cc=${CC:-clang}

usage() { sed -n '2,11p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }
[ $# -ge 2 ] || usage
what=$1 verdite=$2
shift 2
[ -f "$verdite/tools/RecompOne/RecompOne.Runtime/Hardware/Gte.cs" ] || { echo "no Gte.cs under $verdite" >&2; exit 2; }

# native paths for dotnet on Windows (Git Bash)
native() { if command -v cygpath > /dev/null; then cygpath -m "$1"; else printf '%s\n' "$1"; fi; }
case "$(uname -s)" in
    MINGW* | MSYS* | CYGWIN*) prefix='' ext=dll pic='' ;;
    Darwin) prefix=lib ext=dylib pic=-fPIC ;;
    *) prefix=lib ext=so pic=-fPIC ;;
esac

# $1 project dir, $2 output dir: dotnet build with Gte.cs taken from the verditeST checkout
build_cs() {
    dotnet build "$(native "$1")" -c Release -nologo -v quiet \
        -p:VerditeST="$(native "$verdite")" -o "$(native "$2")" > "$2.build.log" ||
        { cat "$2.build.log"; exit 1; }
}

mkdir -p "$out"
case $what in
gtecs)
    n=${1:-100000}
    defs=()
    if [ "${2:-}" = compat ]; then defs=(-DSTGTE_COMPAT_FINAL_SUM); fi
    dir=$out/gtecs
    mkdir -p "$dir"
    build_cs "$here/gte-vs-gtecs" "$dir"
    "$cc" -shared $pic -O2 "${defs[@]}" -o "$dir/${prefix}stgte_ref.$ext" "$root/port/gte/gte.c"
    dotnet "$(native "$dir/GteVsGteCs.dll")" "$n" "${@:2}"
    ;;
libgte)
    [ $# -ge 2 ] || usage
    st=$1 vs=$2
    shift 2
    dir=$out/libgte
    mkdir -p "$dir"
    build_cs "$here/libgte-vs-retail" "$dir"
    # the retail code runs on Gte.cs, so the C side uses Gte.cs's MAC overflow model
    "$cc" -shared $pic -O2 -DSTGTE_COMPAT_FINAL_SUM -I"$root/port/gte" -o "$dir/${prefix}libgte_ref.$ext" \
        "$root/port/gte/gte.c" "$root/port/gte/libgte.c" "$root/port/gte/rcpoly.c" \
        "$here/libgte-vs-retail/shim.c" -lm
    dotnet "$(native "$dir/LibgteVsRetail.dll")" "$(native "$st")" "$(native "$vs")" "$@"
    ;;
*) usage ;;
esac
