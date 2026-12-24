#!/bin/bash
# The built libraries under vamos (amitools) against decode_ref on the host: sound
# and output byte for byte. Run make first. Needs m68k-amigaos-gcc and vamos,
# MPEGA_ALLOW_SKIP=1 lets it pass without them. See README.md.
set -uo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TESTS="$ROOT/tests"
CC="${CROSS_CC:-m68k-amigaos-gcc}"
VAMOS="${VAMOS:-$(command -v vamos || echo "$HOME/amitools-venv/bin/vamos")}"

skip() {
    echo "SKIP: $1"
    [ "${MPEGA_ALLOW_SKIP:-0}" = 1 ] && exit 0
    echo "FAIL: the m68k check did not run. MPEGA_ALLOW_SKIP=1 accepts a skip as a pass."
    exit 1
}
command -v "$CC" >/dev/null 2>&1 || skip "$CC not on PATH (try: export PATH=/opt/amiga/bin:\$PATH)"
[ -x "$VAMOS" ] || skip "vamos not found (pip install amitools machine68k==0.3.0, or set VAMOS=)"

libfile() {   # flavour -> the file make builds
    case $1 in hifi) echo "$ROOT/mpega.library";; bugfix) echo "$ROOT/mpega.library-bugfix-only";; *) echo "$ROOT/mpega.library-$1";; esac
}

for ed in bugfix hifi hifi-forced; do
    lib=$(libfile "$ed")
    [ -f "$lib" ] || { echo "FAIL: $lib missing, run make first"; exit 1; }
    stale=$(find "$ROOT"/src "$ROOT"/Makefile "$ROOT"/mad "$ROOT"/include_aros -newer "$lib" \( -name '*.[ch]' -o -name '*.dat' -o -name Makefile \) | head -1)
    [ -z "$stale" ] || { echo "FAIL: $stale is newer than $lib, run make first"; exit 1; }
done

W="${MPEGA_BUILD_DIR:-/tmp/mpega-m68k.$$}"
# removed at the end
[ -e "$W" ] && { echo "FAIL: MPEGA_BUILD_DIR must not exist yet: $W"; exit 1; }
mkdir -p "$W"
trap 'rm -rf "$W"' EXIT

# decode_ref for the host, built by run.sh
MPEGA_BUILD_DIR="$W/host" bash "$TESTS/run.sh" --keep > "$W/host.log" 2>&1
[ -x "$W/host/decode_ref-hifi-060" ] || { echo "FAIL: host harness did not build"; tail "$W/host.log"; exit 1; }
"$CC" -O2 -Wall -fno-common -noixemul -m68020 -I"$ROOT/include_aros" -o "$W/m68k_decode" "$TESTS/m68k_decode.c" || exit 1

# no library may open on a 68000
"$CC" -O2 -Wall -fno-common -noixemul -m68000 -I"$ROOT/include_aros" -o "$W/m68k_decode000" "$TESTS/m68k_decode.c" || exit 1
for ed in bugfix hifi hifi-forced; do
    d="$W/c000.$ed"
    mkdir -p "$d/libs"
    cp "$(libfile "$ed")" "$d/libs/mpega.library"; cp "$W/m68k_decode000" "$d/"
    r=$(cd "$d" && timeout 60 "$VAMOS" -q -C 68000 --vols-base-dir "$d/vols" -V "vt:$d" -a LIBS:vt:libs \
        -- vt:m68k_decode000 vt:none vt:o.pcm 2> err)
    [ "$r" = NO_LIBRARY ] || { echo "FAIL: $ed on a 68000: ${r:-no output}"; head -3 "$d/err"; exit 1; }
done
echo "68000: all three flavours refuse to open"

# name | m68k args | host args
MODES="default||
q0|--quality=0|--quality=0
mono|--mono|--mono
resamp|--freqdiv=0 --freqmax=24000|--freqdiv=0 --freqmax=24000
seek|--mode=seek|--mode=seek
seeklate|--mode=seek --seekms=1500|--mode=seek --seekms=1500
scale4|--scale=400|--scale=400
mixq|--monoq=0 --monodiv=2|--monoq=0 --monodiv=2
hookshort|--hook=1 --shortread=400|--hook=1
hookseek|--hook=2 --shortread=400 --mode=seek|--hook=2 --mode=seek
lowopen|--lowstack=2 --hook=1 --mode=seek|--hook=1 --mode=seek
lowdecode|--lowstack=1 --hook=2 --mode=seek|--hook=2 --mode=seek
half|--quality=0 --freqdiv=2|--quality=0 --freqdiv=2
quart|--quality=0 --freqdiv=4|--quality=0 --freqdiv=4"

job() {   # job <flavour> <fixture path> <mode line>
    local ed=$1 fx=$2 line=$3 name m68 host f d lib=$1 cpu="" dsp=""
    IFS='|' read -r name m68 host <<< "$line"
    # vamos has no 68060, m68k_decode sets the flag
    [ "$ed" = hifi-060 ] && { lib=hifi; cpu=--cpu060; dsp=--dsp060; }
    f=$(basename "$fx")
    # parallel runs of vamos must not share a folder
    d="$W/j.$ed.$f.$name"
    mkdir -p "$d/libs" "$d/work"
    cp "$(libfile "$lib")" "$d/libs/mpega.library"
    cp "$W/m68k_decode" "$d/"; cp "$fx" "$d/work/"
    # the default stack of vamos is too small for the decoder
    # shellcheck disable=SC2086
    ( cd "$d" && timeout 600 "$VAMOS" -q -C 68020 -s 64 --vols-base-dir "$d/vols" -V "vt:$d" -a LIBS:vt:libs \
        -- vt:m68k_decode "vt:work/$f" vt:work/o.pcm $m68 $cpu > m.txt 2> m.err )
    # shellcheck disable=SC2086
    "$W/host/decode_ref-$ed" "$fx" "$d/h.pcm" $host $dsp > "$d/h.txt" 2>/dev/null
    local p=same t=same
    cmp -s "$d/work/o.pcm" "$d/h.pcm" || p=DIFF
    cmp -s "$d/m.txt" "$d/h.txt" || t=DIFF
    echo "$ed $f $name pcm=$p stdout=$t $(wc -c < "$d/h.pcm") bytes"
    [ "$p$t" = samesame ] && rm -rf "$d"
}
export -f job libfile
export W ROOT VAMOS

for ed in bugfix hifi hifi-forced hifi-060; do
    for fx in "$TESTS"/fixtures/*.mp{3,2,1}; do
        # too loud for the Bugfix edition, see README.md
        [ "$ed" = bugfix ] && [ "$(basename "$fx")" = l3_44_stereo_hot.mp3 ] && continue
        while IFS= read -r line; do printf '%s\0%s\0%s\0' "$ed" "$fx" "$line"; done <<< "$MODES"
    done
done > "$W/jobs"
xargs -0 -n 3 -P "$(nproc 2>/dev/null || echo 4)" bash -c 'job "$0" "$1" "$2"' < "$W/jobs" > "$W/results.txt"

want=$(($(tr -dc '\0' < "$W/jobs" | wc -c) / 3))
total=$(wc -l < "$W/results.txt")
bad=$(grep -c DIFF "$W/results.txt")
echo "m68k vs host: $total runs, $bad differ"
# a killed run writes no line
[ "$total" -eq "$want" ] || { echo "FAIL: only $total of $want runs finished"; exit 1; }
if [ "$bad" -ne 0 ]; then
    grep DIFF "$W/results.txt" | sort | head -20
    first=$(grep DIFF "$W/results.txt" | sort | head -1 | awk '{print "j."$1"."$2"."$3}')
    echo "first difference, vamos stderr:"; head -5 "$W/$first/m.err"
    echo "FAIL"
    exit 1
fi
# nothing opened is no success either
[ "$(grep -vc ' 0 bytes$' "$W/results.txt")" -gt $((total / 2)) ] || { echo "FAIL: most runs decoded nothing"; exit 1; }
echo "PASS"
