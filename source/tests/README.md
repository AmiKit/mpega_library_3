# Tests

```sh
make check           # decode on the host and compare with expected/
make check-asan      # the same with AddressSanitizer and UBSan
make check-m68k      # the built libraries under vamos, run make first
make check-update    # write expected/ anew
make fixtures        # build the test files anew (needs ffmpeg)
```

`make check` needs only gcc. It compiles the sources of the library for the
host, decodes every file in `fixtures/` with every setting in `run.sh`, and
compares the hashes of the sound and of what the library says about the file.
A difference means that the output changed, not that it got worse.

| Configuration | Flags |
|:---:|:---:|
| `bugfix` | `-DFPM_DEFAULT -DOPT_SPEED -DOPT_SSO` |
| `hifi` | `-DFPM_64BIT -DOPT_ACCURACY` |
| `hifi-forced` | `-DFPM_64BIT -DOPT_ACCURACY -DMPEGA_FORCE_HIFI` |
| `hifi-060` | `hifi`, run with its code for the 68060 |

The build folder is in `/tmp`, or `MPEGA_BUILD_DIR` names it. It is removed at
the end, so it must not exist yet.

## Settings

| Name | What it does |
|:---:|:---:|
| `default`, `q0` | high and low quality |
| `div2`, `half`, `quart` | half and a quarter of the sample rate |
| `resamp`, `q0max` | a rate that needs the resampler |
| `mono`, `noright` | one channel: `force_mono`, or no right-hand buffer in five frames of every ten |
| `mixq` | another quality for mono than for stereo |
| `short` | one byte per `Read()` |
| `bigbuf` | a buffer of 64 KB; also prints how much the open reads |
| `hook`, `hookseek`, `hooklate` | reading through a `bs_access` hook, with and without a known size |
| `seek`, `seek0`, `seeklate`, `seekend` | a jump to a third of the song, to the start, to 1.5 s and past the end |
| `failread`, `seekfail`, `nocheckfail` | a `Read()` that fails once: while playing, in a jump, in the open |
| `nocheck` | an open with `check_mpeg` 0 |
| `scale100`, `scale4` | the volume at 100 % and 400 % |
| `loop` | the song twice |
| `reads` | prints the number of `Read()` calls |

Some must give the same sound, and `run.sh` checks that before it writes
anything: `hook`, `short`, `bigbuf`, `failread`, `nocheck` and `scale100` as
`default`, `hookseek` as `seek`, `hooklate` as `seeklate`.

## Test files

| File | What is in it |
|:---:|:---:|
| `l3_44_stereo_cbr128.mp3` | a plain MP3 |
| `l3_48_stereo_vbr.mp3` | VBR with a Xing header |
| `l3_48_stereo_xing0.mp3` | a Xing header with 0 frames |
| `l3_44_notoc.mp3` | a Xing header without a TOC |
| `l3_22_mono_cbr64.mp3`, `l3_8_mono_cbr32.mp3` | MPEG-2 and MPEG-2.5, mono |
| `l2_44_stereo_cbr192.mp2`, `l1_44_joint.mp1` | Layer II and Layer I |
| `l3_44_intensity.mp3`, `l3_22_intensity.mp3` | intensity stereo, every block type |
| `l3_44_monostereo.mp3` | mono, then stereo |
| `l3_44_silence.mp3` | silence, LAME's name in every frame |
| `l3_44_stereo_id3.mp3`, `l3_44_id3_8192.mp3`, `l3_44_two_id3.mp3` | one ID3v2 tag, one of exactly 8192 bytes, two in a row |
| `l3_44_id3_pad_noxing.mp3` | a long ID3v2 tag, padding, no Xing header |
| `l3_44_stereo_id3v1.mp3` | an ID3v1 tag at the end |
| `l3_44_trail_zero.mp3` | 20000 zero bytes at the end |
| `l3_44_junk.mp3` | 9000 random bytes at the start |
| `l3_44_joined.mp3` | two files joined into one |
| `l3_44_midstream.mp3` | a track cut out of a longer one |
| `l3_48_stereo_rgain.mp3`, `l3_22_mono_rgain.mp3` | a ReplayGain tag |
| `l3_44_stereo_loud_a.mp3`, `_b`, `_c` | loud music |
| `l3_44_stereo_hot.mp3` | three times full scale |

The three files with ID3v2 tags hold the same music as
`l3_44_stereo_cbr128.mp3` and must sound the same. The Bugfix edition
overflows at more than twice full scale, so it does not run `hot`.

To add a file, add its block to `make_fixtures.sh`, run only that block and
then `make check-update`. The lines of the other files must not change.

## On the 68k

`make check` does not see the assembler parts, `library_init.c` and
`support.c`. `make check-m68k` runs the built libraries under vamos
(`pip install amitools machine68k==0.3.0`) and compares them with the host,
byte for byte. It needs `m68k-amigaos-gcc` in the path.

- vamos never reports a small stack or a 68060. `m68k_decode --lowstack` and
  `--cpu060` pretend one.
- It says nothing about speed. See [`bench/README.md`](bench/README.md)

`make` runs `check_swap_cleanup.py` and `check_060.py` on every library: the
first one looks for a wrong stack pointer after `StackSwap()`, the second one
for 64-bit multiplications in the code for the 68060.

## Test builds

`make mpega.library_020_all PHASE=2` writes `[P2]` into the version string, so
that `version LIBS:mpega.library` tells two builds apart.
