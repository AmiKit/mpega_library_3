#!/bin/bash
#
# Decodes every file in fixtures/ with the sources of the library, in many player
# settings, and compares hashes with expected/. See README.md.
#
#   run.sh              compare
#   run.sh --update     write expected/ anew
#   run.sh --asan       with AddressSanitizer and UBSan
#   run.sh --config=X   only one configuration
#   run.sh --keep       keep the build folder
#
set -uo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TESTS="$ROOT/tests"
CC="${CC:-gcc}"

UPDATE=0; ASAN=0; KEEP=0; ONLY=""
for a in "$@"; do
    case "$a" in
        --update)    UPDATE=1 ;;
        --asan)      ASAN=1 ;;
        --keep)      KEEP=1 ;;
        --config=*)  ONLY="${a#--config=}" ;;
        -h|--help)   sed -n '/^#/!q;2,$p' "$0"; exit 0 ;;
        *) echo "unknown option: $a" >&2; exit 2 ;;
    esac
done

BUILD="${MPEGA_BUILD_DIR:-/tmp/mpega-check.$$}"
# removed at the end
[ -e "$BUILD" ] && { echo "MPEGA_BUILD_DIR must not exist yet: $BUILD" >&2; exit 2; }
mkdir -p "$BUILD"
cleanup() { [ "$KEEP" = 1 ] || rm -rf "$BUILD"; }
trap cleanup EXIT

MAD_SRC="resample tag crc fixed bit timer stream frame synth layer12 layer3 huffman"

# __AROS__: CALLHOOK without 68k assembler
CFLAGS_BASE="-std=gnu89 -g -D__AROS__ -DHAVE_CONFIG_H -DNDEBUG -Wundef
 -I$TESTS/shim -I$ROOT/include_aros -I$ROOT/mad -I$ROOT/src
 -fno-strict-aliasing -fno-builtin-bcopy -fno-builtin-bzero
 -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast -Wno-deprecated-declarations"

if [ "$ASAN" = 1 ]; then
    CFLAGS_BASE="$CFLAGS_BASE -O1 -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all"
else
    CFLAGS_BASE="$CFLAGS_BASE -O2"
fi

# the flags of the Makefile; hifi-060 is hifi with --dsp060
config_flags() {
    case "$1" in
        bugfix)      echo "-DFPM_DEFAULT -DOPT_SPEED -DOPT_SSO" ;;
        hifi)        echo "-DFPM_64BIT -DOPT_ACCURACY" ;;
        hifi-forced) echo "-DFPM_64BIT -DOPT_ACCURACY -DMPEGA_FORCE_HIFI" ;;
        hifi-060)    echo "-DFPM_64BIT -DOPT_ACCURACY" ;;
        *) return 1 ;;
    esac
}
CONFIGS="bugfix hifi hifi-forced hifi-060"
[ -n "$ONLY" ] && CONFIGS="$ONLY"

# name:arguments, see README.md
MATRIX="default:
mono:--mono
q0:--quality=0
div2:--freqdiv=2 --freqmax=24000
resamp:--freqdiv=0 --freqmax=24000
short:--shortread=1
seek:--mode=seek
seek0:--mode=seek --seekms=0
seeklate:--mode=seek --seekms=1500
seekend:--mode=seek --seekms=99999
mixq:--monoq=0 --monodiv=2
q0max:--quality=0 --freqdiv=0 --freqmax=32000
hook:--hook=1
hookseek:--hook=2 --shortread=100 --mode=seek
hooklate:--hook=1 --mode=seek --seekms=1500
scale4:--scale=400
scale100:--scale=100
bigbuf:--bufsize=65536 --shortread=400 --openbytes
failread:--shortread=400 --failread=5
seekfail:--mode=seek --seekms=1500 --seekfail
nocheck:--nocheck
nocheckfail:--nocheck --failfirst
loop:--mode=loop
reads:--reads
half:--quality=0 --freqdiv=2
quart:--quality=0 --freqdiv=4
noright:--noright --mode=seek"

shopt -s nullglob
FIXTURES=("$TESTS"/fixtures/*.mp{3,2,1})
shopt -u nullglob
if [ ${#FIXTURES[@]} -eq 0 ]; then
    echo "No fixtures found. Run tests/make_fixtures.sh first." >&2
    exit 2
fi

mkdir -p "$TESTS/expected"
rc_total=0

for cfg in $CONFIGS; do
    flags="$(config_flags "$cfg")" || { echo "unknown config: $cfg" >&2; exit 2; }
    bin="$BUILD/decode_ref-$cfg"

    printf '=== building %-12s ' "$cfg"
    srcs=("$ROOT/src/wrap_mpega.c" "$TESTS/shim/amiga_shim.c" "$TESTS/decode_ref.c")
    for m in $MAD_SRC; do srcs+=("$ROOT/mad/$m.c"); done
    : > "$BUILD/build-$cfg.log"
    ok=1
    case "$flags" in *FPM_64BIT*)
        # the second copy for the 68060, as in the Makefile
        for m in layer12 layer3 synth resample; do
            $CC $CFLAGS_BASE $flags -DMPEGA_060INT -include "$ROOT/mad/dsp060.h" -c "$ROOT/mad/$m.c" \
                -o "$BUILD/${m}_060-$cfg.o" 2>> "$BUILD/build-$cfg.log" || ok=0
            srcs+=("$BUILD/${m}_060-$cfg.o")
        done ;;
    esac
    dsp=""
    [ "$cfg" = hifi-060 ] && dsp=--dsp060

    if [ "$ok" = 0 ] || ! $CC $CFLAGS_BASE $flags -o "$bin" "${srcs[@]}" 2>> "$BUILD/build-$cfg.log"; then
        echo "FAILED"
        sed 's/^/    /' "$BUILD/build-$cfg.log" | head -40
        exit 1
    fi
    warn=$(grep -c 'warning:' "$BUILD/build-$cfg.log" || true)
    echo "ok (${warn} warnings)"
    [ "$warn" = 0 ] || { grep 'warning:' "$BUILD/build-$cfg.log" | sed 's/^/    /' | head; rc_total=1; }

    manifest="$BUILD/manifest-$cfg.txt"
    : > "$manifest"

    while IFS= read -r entry; do
        name="${entry%%:*}"
        args="${entry#*:}"
        for fx in "${FIXTURES[@]}"; do
            base="$(basename "$fx")"
            # too loud for the Bugfix edition, see README.md
            [ "$cfg" = bugfix ] && [ "$base" = l3_44_stereo_hot.mp3 ] && continue
            pcm="$BUILD/out.pcm"
            info="$BUILD/out.txt"
            rm -f "$pcm" "$info"

            # shellcheck disable=SC2086
            "$bin" "$fx" "$pcm" $args $dsp > "$info" 2> "$BUILD/err.txt"
            rc=$?

            if [ "$ASAN" = 1 ] && [ -s "$BUILD/err.txt" ] && grep -qE 'runtime error|AddressSanitizer' "$BUILD/err.txt"; then
                echo "  SANITIZER $cfg/$base/$name"
                sed 's/^/    /' "$BUILD/err.txt" | head -25
                rc_total=1
            fi

            ph=$( [ -f "$pcm" ]  && sha256sum "$pcm"  | cut -c1-16 || echo "-")
            ih=$( [ -f "$info" ] && sha256sum "$info" | cut -c1-16 || echo "-")
            printf '%-26s %-8s rc=%-3s pcm=%s info=%s\n' "$base" "$name" "$rc" "$ph" "$ih" >> "$manifest"
        done
    done <<< "$MATRIX"

    # Rows that must agree, see README.md. Before anything is written.
    broken=$(awk '
        { split($4, a, "="); pcm[$1 " " $2] = a[2]; row[$1 " " $2] = $3 " " $4 " " $5; fx[$1]; name[$2] }
        function same(x, y) { if (pcm[x] != pcm[y]) print "      " x "  !=  " y }
        END {
            for (f in fx) {
                same(f " hook", f " default"); same(f " hookseek", f " seek"); same(f " hooklate", f " seeklate")
                same(f " bigbuf", f " default"); same(f " scale100", f " default")
                same(f " failread", f " default")
                if (f != "l3_44_junk.mp3") same(f " nocheck", f " default")
                if (row[f " short"] != row[f " default"]) print "      " f " short  !=  " f " default"
            }
            split("l3_44_stereo_id3.mp3 l3_44_id3_8192.mp3 l3_44_two_id3.mp3", other, " ")
            for (n in name) for (i in other) {
                x = other[i] " " n; y = "l3_44_stereo_cbr128.mp3 " n
                if (n == "bigbuf" || n == "reads") same(x, y)
                else if (row[x] != row[y]) print "      " x "  !=  " y
            }
            same("l3_44_trail_zero.mp3 default", "l3_44_stereo_cbr128.mp3 default")
        }' "$manifest" | sort)
    if [ -n "$broken" ]; then
        echo "    *** rows that must agree differ ***"
        echo "$broken"
        rc_total=1
        if [ "$UPDATE" = 1 ]; then echo "    baseline NOT written"; continue; fi
    fi

    exp="$TESTS/expected/$cfg.txt"
    if [ "$UPDATE" = 1 ]; then
        cp "$manifest" "$exp"
        echo "    baseline written: tests/expected/$cfg.txt"
    elif [ ! -f "$exp" ]; then
        echo "    NO BASELINE for $cfg, run with --update on a known-good tree" >&2
        rc_total=1
    elif diff -u "$exp" "$manifest" > "$BUILD/diff-$cfg.txt"; then
        echo "    unchanged vs baseline ($(wc -l < "$manifest") runs)"
    else
        echo "    *** OUTPUT CHANGED vs baseline ***"
        sed 's/^/    /' "$BUILD/diff-$cfg.txt"
        rc_total=1
    fi
done

echo
if [ "$rc_total" = 0 ]; then echo "PASS"; else echo "FAIL"; fi
[ "$KEEP" = 1 ] && echo "build kept in $BUILD"
exit $rc_total
