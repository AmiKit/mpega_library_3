#!/bin/bash
#
# Builds the test files. They are in the repository, so run this only to add one,
# and then only its block: another version of ffmpeg or LAME would change the rest.
# Needs ffmpeg with libmp3lame. README.md says what each file is for.
#
set -euo pipefail

cd "$(dirname "$0")"
mkdir -p fixtures

DUR=2
OUTOPTS="-flags +bitexact -map_metadata -1"   # output-side options

echo "Generating fixtures with $(ffmpeg -version 2>/dev/null | head -1)"

gen() {   # gen <outfile> <ffmpeg input+codec args...>
    local out="fixtures/$1"; shift
    rm -f "$out"
    # shellcheck disable=SC2086
    ffmpeg -hide_banner -loglevel error -y "$@" $OUTOPTS "$out"
    printf '  %-26s %8s bytes\n' "$(basename "$out")" "$(stat -c%s "$out")"
}

# left and right differ, so that a mix-up of the channels shows
STEREO_44="-fflags +bitexact -f lavfi -i sine=f=440:r=44100:d=$DUR
           -fflags +bitexact -f lavfi -i sine=f=660:r=44100:d=$DUR
           -filter_complex [0][1]amerge=inputs=2"
STEREO_48="-fflags +bitexact -f lavfi -i sine=f=1000:r=48000:d=$DUR
           -fflags +bitexact -f lavfi -i anoisesrc=c=pink:r=48000:d=$DUR:seed=42
           -filter_complex [0][1]amerge=inputs=2"

gen l3_44_stereo_cbr128.mp3 $STEREO_44 -c:a libmp3lame -b:a 128k -ac 2
gen l3_48_stereo_vbr.mp3    $STEREO_48 -c:a libmp3lame -q:a 4 -ac 2
gen l3_22_mono_cbr64.mp3    -fflags +bitexact -f lavfi -i sine=f=300:r=22050:d=$DUR -c:a libmp3lame -b:a 64k -ac 1
gen l3_8_mono_cbr32.mp3     -fflags +bitexact -f lavfi -i sine=f=200:r=8000:d=$DUR  -c:a libmp3lame -b:a 32k -ac 1
gen l2_44_stereo_cbr192.mp2 $STEREO_44 -c:a mp2 -b:a 192k -ac 2
# without an Info frame: LAME's name stands in the free space of every frame here
gen l3_44_silence.mp3       -fflags +bitexact -f lavfi -i anullsrc=r=44100:cl=stereo -t $DUR -c:a libmp3lame -b:a 128k -ac 2 -write_xing 0

# an ID3v2 tag in front
rm -f fixtures/l3_44_stereo_id3.mp3
# shellcheck disable=SC2086
ffmpeg -hide_banner -loglevel error -y $STEREO_44 -c:a libmp3lame -b:a 128k -ac 2 \
    -flags +bitexact -id3v2_version 3 \
    -metadata title=mpega-fixture -metadata artist=synthetic \
    -metadata comment="$(head -c 600 /dev/zero | tr '\0' 'x')" \
    fixtures/l3_44_stereo_id3.mp3
printf '  %-26s %8s bytes\n' l3_44_stereo_id3.mp3 "$(stat -c%s fixtures/l3_44_stereo_id3.mp3)"

# --- an ID3v2 tag of 8192 bytes, exactly one buffer ----------------------------
rm -f fixtures/l3_44_id3_8192.mp3
ffmpeg -hide_banner -loglevel error -y $STEREO_44 -c:a libmp3lame -b:a 128k -ac 2 \
    -flags +bitexact -id3v2_version 0 -write_id3v1 0 /tmp/id3base.mp3
python3 - <<'PY'
payload = 8192 - 10
syncsafe = bytes([(payload >> 21) & 0x7F, (payload >> 14) & 0x7F,
                  (payload >> 7) & 0x7F, payload & 0x7F])
tag = b"ID3" + bytes([3, 0, 0]) + syncsafe + b"\x00" * payload
assert len(tag) == 8192
open("fixtures/l3_44_id3_8192.mp3", "wb").write(tag + open("/tmp/id3base.mp3", "rb").read())
PY
rm -f /tmp/id3base.mp3
printf '  %-26s %8s bytes  (ID3v2 total exactly 8192)\n' l3_44_id3_8192.mp3 "$(stat -c%s fixtures/l3_44_id3_8192.mp3)"

# --- an ID3v1 tag at the end ---------------------------------------------------
# Not written by ffmpeg, whose tag depends on its version.
rm -f fixtures/l3_44_stereo_id3v1.mp3
python3 - <<'PY'
def field(s, n):
    return s.encode("ascii").ljust(n, b"\x00")[:n]

tag = (b"TAG" + field("mpega regression", 30) + field("mpega.library", 30)
       + field("test fixtures", 30) + field("2026", 4)
       + field("trailing ID3v1 end of stream", 30) + bytes([12]))
assert len(tag) == 128 and tag[:3] == b"TAG"
open("fixtures/l3_44_stereo_id3v1.mp3", "wb").write(
    open("fixtures/l3_44_stereo_cbr128.mp3", "rb").read() + tag)
PY
printf '  %-26s %8s bytes  (128-byte ID3v1 trailer)\n' l3_44_stereo_id3v1.mp3 "$(stat -c%s fixtures/l3_44_stereo_id3v1.mp3)"

# --- loud music ----------------------------------------------------------------
# Three pieces of 2.5 s from the AmiKit X13 theme (Remix). Tones are no substitute:
# clipping needs all subbands at once. The song is not in the repository, LOUD_SRC
# names it.
LOUD_SRC="${LOUD_SRC:-AmiKitX13Remix.mp3}"
if [ -f "$LOUD_SRC" ]; then
    for spec in "a 100.0" "b 107.5" "c 113.5"; do
        n=${spec%% *}; ss=${spec##* }
        ffmpeg -hide_banner -loglevel error -y -ss "$ss" -t 2.5 -i "$LOUD_SRC" -map 0:a \
            -c:a libmp3lame -b:a 320k -ac 2 -ar 44100 -fflags +bitexact \
            -id3v2_version 0 -write_id3v1 0 "fixtures/l3_44_stereo_loud_$n.mp3"
        printf '  %-26s %8s bytes  (loud excerpt @ %s s)\n' \
            "l3_44_stereo_loud_$n.mp3" "$(stat -c%s "fixtures/l3_44_stereo_loud_$n.mp3")" "$ss"
    done
else
    echo "  (loud fixtures kept as committed; source track not present)"
fi

# --- a ReplayGain tag ----------------------------------------------------------
# -13.2 dB in a LAME tag, in MPEG-1 stereo and in 22 kHz mono, where the CRC of the
# tag covers fewer bytes.
rm -f fixtures/l3_48_stereo_rgain.mp3 fixtures/l3_22_mono_rgain.mp3
python3 - <<'PY'
def make(src, dst, head):
    # The Info frame: "head" is the frame header and the side info in front of the
    # Xing part (120 bytes). In the LAME tag behind it the Radio Replay Gain is at 15
    # and the CRC at 34.
    buf = bytearray(open("fixtures/" + src, "rb").read())
    mark = max(buf.find(b"Xing"), buf.find(b"Info"))
    assert mark >= head, "no Xing/Info header"
    f, lame = mark - head, mark + 120
    assert buf[f] == 0xFF and (buf[f + 1] & 0xE0) == 0xE0, "no sync at frame start"

    # tag.c wants LAME here
    buf[lame:lame + 9] = b"LAME3.100"

    # radio, set by the artist, negative, 13.2 dB
    field = (1 << 13) | (1 << 10) | (1 << 9) | 132
    buf[lame + 15:lame + 17] = field.to_bytes(2, "big")

    # CRC-16/ARC
    crc = 0
    for b in buf[f:lame + 34]:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    buf[lame + 34:lame + 36] = crc.to_bytes(2, "big")

    open("fixtures/" + dst, "wb").write(bytes(buf))

make("l3_48_stereo_vbr.mp3", "l3_48_stereo_rgain.mp3", 36)
make("l3_22_mono_cbr64.mp3", "l3_22_mono_rgain.mp3", 13)
PY
for f in l3_48_stereo_rgain.mp3 l3_22_mono_rgain.mp3; do
    printf '  %-26s %8s bytes  (Radio RG -13.2 dB, originator set)\n' $f "$(stat -c%s fixtures/$f)"
done

# --- a mono part, then a stereo part -------------------------------------------
rm -f fixtures/l3_44_monostereo.mp3
ffmpeg -hide_banner -loglevel error -y -fflags +bitexact -f lavfi -i sine=f=500:r=44100:d=1 \
    -c:a libmp3lame -b:a 64k -ac 1 -flags +bitexact -map_metadata -1 \
    -id3v2_version 0 -write_id3v1 0 -write_xing 0 /tmp/monopart.mp3
python3 - <<'PY'
st = open("fixtures/l3_44_stereo_cbr128.mp3", "rb").read()
skip = 0
if st[:3] == b"ID3":
    skip = 10 + ((st[6] & 0x7F) << 21 | (st[7] & 0x7F) << 14 | (st[8] & 0x7F) << 7 | (st[9] & 0x7F))
assert st[skip] == 0xFF and (st[skip + 1] & 0xE0) == 0xE0, "no sync after ID3v2"
open("fixtures/l3_44_monostereo.mp3", "wb").write(open("/tmp/monopart.mp3", "rb").read() + st[skip:])
PY
rm -f /tmp/monopart.mp3
printf '  %-26s %8s bytes  (mono, then stereo)\n' l3_44_monostereo.mp3 "$(stat -c%s fixtures/l3_44_monostereo.mp3)"

# --- a Xing header with 0 frames -----------------------------------------------
# Written by encoders that do not know the length yet.
rm -f fixtures/l3_48_stereo_xing0.mp3
python3 - <<'PY'
buf = bytearray(open("fixtures/l3_48_stereo_vbr.mp3", "rb").read())
mark = buf.find(b"Xing")
assert mark >= 36, "no Xing header"
flags = int.from_bytes(buf[mark + 4:mark + 8], "big")
assert flags & 1, "Xing header carries no frame count"
buf[mark + 8:mark + 12] = bytes(4)
f = mark - 36
crc = 0
for b in buf[f:f + 190]:
    crc ^= b
    for _ in range(8):
        crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
buf[f + 0xBE] = crc >> 8
buf[f + 0xBF] = crc & 0xFF
open("fixtures/l3_48_stereo_xing0.mp3", "wb").write(bytes(buf))
PY
printf '  %-26s %8s bytes  (Xing frames = 0)\n' l3_48_stereo_xing0.mp3 "$(stat -c%s fixtures/l3_48_stereo_xing0.mp3)"

# --- VBR without a TOC ---------------------------------------------------------
# Half a second of silence, then noise: the bitrate of one frame says nothing about
# the rest.
rm -f fixtures/l3_44_notoc.mp3
ffmpeg -hide_banner -loglevel error -y \
    -fflags +bitexact -f lavfi -i anoisesrc=c=pink:r=44100:d=$DUR:a=0.5:seed=42 \
    -fflags +bitexact -f lavfi -i anoisesrc=c=pink:r=44100:d=$DUR:a=0.5:seed=7 \
    -filter_complex "[0][1]amerge=inputs=2,volume=volume=0:enable='lt(t,0.5)'" \
    -c:a libmp3lame -q:a 2 -ac 2 $OUTOPTS /tmp/notocbase.mp3
python3 - <<'PY'
buf = bytearray(open("/tmp/notocbase.mp3", "rb").read())
mark = buf.find(b"Xing")
assert mark >= 36, "no Xing header"
flags = int.from_bytes(buf[mark + 4:mark + 8], "big")
assert flags & 3 == 3 and flags & 4, "Xing header with frames, bytes and TOC expected"
buf[mark + 4:mark + 8] = (flags & ~4).to_bytes(4, "big")
open("fixtures/l3_44_notoc.mp3", "wb").write(bytes(buf))
PY
rm -f /tmp/notocbase.mp3
printf '  %-26s %8s bytes  (silence then noise, Xing without TOC)\n' l3_44_notoc.mp3 "$(stat -c%s fixtures/l3_44_notoc.mp3)"

# --- a long ID3v2 tag, padding and no Xing header ------------------------------
# Through a hook that does not know the size, the size is a guess, and smaller than
# what is skipped in front of the music.
rm -f fixtures/l3_44_id3_pad_noxing.mp3
ffmpeg -hide_banner -loglevel error -y $STEREO_44 -c:a libmp3lame -b:a 128k -ac 2 \
    -flags +bitexact -map_metadata -1 -id3v2_version 0 -write_id3v1 0 -write_xing 0 /tmp/padbase.mp3
python3 - <<'PY'
payload = 10000 - 10
syncsafe = bytes([(payload >> 21) & 0x7F, (payload >> 14) & 0x7F,
                  (payload >> 7) & 0x7F, payload & 0x7F])
tag = b"ID3" + bytes([3, 0, 0]) + syncsafe + bytes(payload)
assert len(tag) == 10000
audio = open("/tmp/padbase.mp3", "rb").read()
assert audio[0] == 0xFF and (audio[1] & 0xE0) == 0xE0, "audio must start with a frame"
assert b"Xing" not in audio[:200] and b"Info" not in audio[:200], "no Xing/Info header wanted"
open("fixtures/l3_44_id3_pad_noxing.mp3", "wb").write(tag + bytes(100) + audio)
PY
rm -f /tmp/padbase.mp3
printf '  %-26s %8s bytes  (ID3v2 10000 + 100 padding, no Xing)\n' l3_44_id3_pad_noxing.mp3 "$(stat -c%s fixtures/l3_44_id3_pad_noxing.mp3)"

# --- a track cut out of a longer one -------------------------------------------
# The first frame needs data from before the cut.
python3 - <<'PY'
BR = [0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320]
SR = [44100, 48000, 32000]
d = open("fixtures/l3_44_stereo_cbr128.mp3", "rb").read()
i = 10 + (d[6] << 21 | d[7] << 14 | d[8] << 7 | d[9]) if d[:3] == b"ID3" else 0
frames = []                                    # (offset, main_data_begin)
while i + 6 < len(d) and d[i] == 0xFF and (d[i + 1] & 0xFE) == 0xFA:
    o = i + (4 if d[i + 1] & 1 else 6)         # side info, after the CRC if any
    frames.append((i, d[o] << 1 | d[o + 1] >> 7))
    i += 144000 * BR[d[i + 2] >> 4] // SR[d[i + 2] >> 2 & 3] + (d[i + 2] >> 1 & 1)
assert i == len(d), "MPEG-1 Layer III frames up to the end expected"
k = next(n for n in range(15, len(frames)) if frames[n][1] > 0)
open("fixtures/l3_44_midstream.mp3", "wb").write(d[frames[k][0]:])
print("  cut at frame %d, main_data_begin %d" % (k, frames[k][1]))
PY
printf '  %-26s %8s bytes  (cut mid-stream, no Xing)\n' l3_44_midstream.mp3 "$(stat -c%s fixtures/l3_44_midstream.mp3)"

# --- two ID3v2 tags ------------------------------------------------------------
# Some programs do not remove the old one.
python3 - <<'PY'
d = open("fixtures/l3_44_stereo_cbr128.mp3", "rb").read()
assert d[:3] == b"ID3", "cbr128 must start with a tag"
audio = d[10 + (d[6] << 21 | d[7] << 14 | d[8] << 7 | d[9]):]
payload = 10000 - 10
tag = b"ID3" + bytes([3, 0, 0]) + bytes([(payload >> s) & 0x7F for s in (21, 14, 7, 0)]) + bytes(payload)
assert len(tag) == 10000
open("fixtures/l3_44_two_id3.mp3", "wb").write(tag + tag + audio)
PY
printf '  %-26s %8s bytes  (two 10000-byte ID3v2 tags)\n' l3_44_two_id3.mp3 "$(stat -c%s fixtures/l3_44_two_id3.mp3)"

# --- junk in front of the music ------------------------------------------------
# More than a buffer, so it opens only with check_mpeg 0. The last 100 bytes are
# 0xff, each looks like the start of a frame.
python3 - <<'PY'
import random
d = open("fixtures/l3_44_stereo_cbr128.mp3", "rb").read()
audio = d[10 + (d[6] << 21 | d[7] << 14 | d[8] << 7 | d[9]):]
random.seed(1)
open("fixtures/l3_44_junk.mp3", "wb").write(bytes(random.getrandbits(8) for _ in range(8900)) + b"\xff" * 100 + audio)
PY
printf '  %-26s %8s bytes  (9000 junk bytes in front)\n' l3_44_junk.mp3 "$(stat -c%s fixtures/l3_44_junk.mp3)"

# --- two files joined into one -------------------------------------------------
# The tags of both are in the middle. The zero bytes put the second tag on the end
# of a short read, and the tag at the very end is cut.
python3 - <<'PY'
a = open("fixtures/l3_44_stereo_id3v1.mp3", "rb").read()
t = 10 + (a[6] << 21 | a[7] << 14 | a[8] << 7 | a[9])
b = open("fixtures/l3_44_stereo_cbr128.mp3", "rb").read()
open("fixtures/l3_44_joined.mp3", "wb").write(a[:t] + bytes(39) + a[t:] + b + b"TAG" + b" " * 60)
PY
printf '  %-26s %8s bytes  (two files joined)\n' l3_44_joined.mp3 "$(stat -c%s fixtures/l3_44_joined.mp3)"

# --- zero bytes after the music ------------------------------------------------
python3 - <<'PY'
d = open("fixtures/l3_44_stereo_cbr128.mp3", "rb").read()
open("fixtures/l3_44_trail_zero.mp3", "wb").write(d + bytes(20000))
PY
printf '  %-26s %8s bytes  (20000 zero bytes after the audio)\n' l3_44_trail_zero.mp3 "$(stat -c%s fixtures/l3_44_trail_zero.mp3)"

# --- three times full scale ----------------------------------------------------
# 7 added to every global_gain, as MP3Gain does.
python3 - <<'PY'
d = bytearray(open("fixtures/l3_44_stereo_loud_a.mp3", "rb").read())
BR = [0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320]
SR = [44100, 48000, 32000]
i = 0
while i + 36 < len(d):
    assert d[i] == 0xFF and d[i + 1] == 0xFB and d[i + 3] >> 6 != 3, "MPEG-1 L3 stereo, no CRC"
    if d[i + 36:i + 40] not in (b"Xing", b"Info"):
        si = int.from_bytes(d[i + 4:i + 36], "big")
        for k in range(4):                      # granule x channel, 59 bits each
            shift = 256 - (20 + k * 59 + 21) - 8
            g = (si >> shift) & 0xFF
            si = si & ~(0xFF << shift) | (min(g + 7, 255) << shift)
        d[i + 4:i + 36] = si.to_bytes(32, "big")
    i += 144000 * BR[d[i + 2] >> 4] // SR[d[i + 2] >> 2 & 3] + (d[i + 2] >> 1 & 1)
open("fixtures/l3_44_stereo_hot.mp3", "wb").write(bytes(d))
PY
printf '  %-26s %8s bytes  (loud_a + 10.5 dB through global_gain)\n' l3_44_stereo_hot.mp3 "$(stat -c%s fixtures/l3_44_stereo_hot.mp3)"

# --- Layer I -------------------------------------------------------------------
# ffmpeg cannot write it. Joint stereo, 192 kbit/s, noise in 12 subbands, the last 8
# of them shared. W are the sample widths. All ones is not a valid sample, and a
# frame with a false sync word is drawn again.
python3 - <<'PY'
import random
random.seed(1)
W = [9, 8, 7, 6, 6, 5, 5, 4] + [6, 5, 5, 4, 4, 3, 3, 2]
SIZE = 12 * 192000 // 44100 * 4
out = b""
while len(out) < 230 * SIZE:
    bits = f"{0xFFFF6040:032b}" + "".join(f"{n - 1:04b}" for n in W) + "0000" * 20
    bits += "".join(f"{15 + sb:06b}{18 + sb:06b}" for sb in range(12))
    bits += "".join(f"{random.randrange(2 ** n - 1):0{n}b}" for _ in range(12) for n in W)
    frame = int(bits.ljust(SIZE * 8, "0"), 2).to_bytes(SIZE, "big")
    if not any(a == 0xFF and b >= 0xE0 for a, b in zip(frame[1:], frame[2:])):
        out += frame
open("fixtures/l1_44_joint.mp1", "wb").write(out)
PY
printf '  %-26s %8s bytes  (Layer I)\n' l1_44_joint.mp1 "$(stat -c%s fixtures/l1_44_joint.mp1)"

# --- intensity stereo ----------------------------------------------------------
# LAME cannot write it. Every block type, half of the frames with M/S. The left
# channel is noise of 0 and +-1, the right one sends only its positions, below 7:
# ffmpeg, which these files are compared with, ignores the illegal one of MPEG-2.
# In half of the MPEG-2 frames the upper bands send no position.
python3 - <<'PY'
import random
def make(dst, head, size, lsf, slen, bands):
    random.seed(1)
    out = b""
    while len(out) < 80 * size:
        g = len(out) // size * (2 - lsf)    # granules written so far
        ms = g // 8 % 2
        side, main = "0" * (10 if lsf else 20), ""
        for ch in [0, 1] * (2 - lsf):
            block, mixed, cut = g % 4, int(g % 8 > 4), lsf * (g // 16 % 2)
            g += ch
            if ch:
                widths = zip(slen[:3 - cut], bands[1 + mixed if block == 2 else 0])
                part = "".join(f"{random.randrange(7):0{s}b}" for s, k in widths for _ in range(k))
            else:
                part = ""
                for _ in range(144):
                    v = random.randrange(16)
                    part += f"{15 - v:04b}" + "".join(random.choice("01") for _ in range(bin(v).count("1")))
            # part2_3_length, no big_values, global_gain, scalefac_compress
            side += f"{len(part):012b}{0:09b}{180:08b}" + (f"{random.randrange(330, 332) - 6 * cut:09b}" if lsf else "1111") * ch + "0" * (9 if lsf else 4) * (1 - ch)
            side += (f"1{block:02b}{mixed}" + "0" * 19 if block else "0" * 23) + ("01" if lsf else "001")
            main += part
        bits = f"{head | (1 + 2 * ms) << 4:032b}" + side + main
        frame = int(bits.ljust(size * 8, "0"), 2).to_bytes(size, "big")
        if not any(a == 0xFF and b >= 0xE0 for a, b in zip(frame[1:], frame[2:])):
            out += frame
    open("fixtures/" + dst, "wb").write(out)

make("l3_44_intensity.mp3", 0xFFFB9040, 417, 0, (4, 3), ((11, 10), (18, 18), (17, 18)))
make("l3_22_intensity.mp3", 0xFFF38040, 208, 1, (4, 3, 3), ((7, 7, 7), (12, 12, 12), (6, 15, 12)))
PY
for f in l3_44_intensity.mp3 l3_22_intensity.mp3; do
    printf '  %-26s %8s bytes  (intensity stereo)\n' $f "$(stat -c%s fixtures/$f)"
done

echo
echo "Fixture checksums (commit these together with the files):"
rm -f fixtures/SHA256SUMS
( cd fixtures && sha256sum ./*.mp{3,2,1} > SHA256SUMS )
cat fixtures/SHA256SUMS
