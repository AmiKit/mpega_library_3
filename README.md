# mpega.library

Fast Hi-Fi MP3 decoder library for AmigaOS 3. It replaces the
[original libmad edition](https://aminet.net/util/libs/mpega_libmad.lha)
from 2004 by S. Skjæret.

The new version is as fast as the original one, but its sound decoding is
precise. It also fixes two dozen bugs. To install it, just replace the
library in `LIBS:` and reboot.

![mpega.library 3](images/mpega-hifi-box.png)

## Download

**[mpega_library_3.lha](https://github.com/AmiKit/mpega_library_3/releases/latest)**, also on Aminet: util/libs

## Highlights

- Hi-Fi quality at the speed of the original libmad edition of mpega.library
  from 2004: it decodes as precisely as today's computers do, yet needs no
  more CPU.
- No crackle in the Hi-Fi editions, even on MP3s made louder than a CD
  allows (with MP3Gain, for example).
- Two dozen fixes: no more crashes, freezes or music that stops early
  ([see what's fixed](#what-was-fixed))

## Three editions

- **`mpega.library`** (recommended)<br>
  The Hi-Fi edition. It follows the player's settings (quality, frequency,
  mono, volume, loudness tag). To install it, copy it to `LIBS:` (replace
  the old version).

- **`more/mpega.library-hifi-forced`**<br>
  The Hi-Fi edition, but always at the highest quality, even when the player
  asks for less to save CPU. For fast Amigas: emulation and a PiStorm.

- **`more/mpega.library-bugfix-only`**<br>
  The original libmad edition of mpega.library from 2004, but bugfixed
  ([see what's fixed](#what-was-fixed)), with the old, less precise
  calculations: the sound quality is lower and very loud MP3s still
  crackle. On a 68060, install this one if precise sound isn't your
  priority: it is much faster there.

All three editions contain every fix.

## Installation

Requires Kickstart 2.04 or newer. No FPU required.

1. Copy `mpega.library` to `LIBS:`, replacing the old one (keep a backup if
   you like). For another edition, copy it from the `more` drawer to
   `LIBS:mpega.library` instead.
2. Reboot, or quit your player and type `Avail FLUSH` in a Shell, so that
   the new library is loaded.

Nothing to configure: your player and AHI settings stay as they are.
`version LIBS:mpega.library` shows the edition in brackets, e.g. `[Hi-Fi]`.

For bug reports, open an [Issue here](https://github.com/AmiKit/mpega_library_3/issues)

## Sound quality

The Hi-Fi edition gives you the same sound as a modern PC playing the same
MP3. I played four full tracks on both and compared them:

| Track | Kind of MP3 | Hi-Fi edition vs. PC | Bugfix edition vs. PC |
|:---:|:---:|:---:|:---:|
| AmiKit X13 theme | variable bitrate, 48 kHz | 100 % match | 14 % match |
| AmiKit X13 theme (remix) | variable bitrate, 48 kHz, very loud | 100 % match | 14 % match |
| Sundial Aeon - Startup Sequence | 320 kb/s, with a loudness tag | 100 % match | 25 % match |
| The Future Sound of London - Smokin Japanese Babe | 128 kb/s, the usual kind | 100 % match | 16 % match |

Also tested in AmigaAMP, AMPlifier and TKPlayer, two of them playing at once.

## What was fixed

The fixes you were most likely to run into:

- It crashed with players that give it little memory to work in.
- Music from the network, a pipe, the serial port or a CD stopped after a
  few seconds. It now plays to the end.
- Every track lost its last fraction of a second, and the shown length was
  a little short.
- Mono dropped the right channel. Both channels are now mixed.
- Jumping to a point under one second restarted the track, and jumping
  into some files failed on perfectly good audio.
- Files under 2 KB would not open, and some tags corrupted memory.
- MP3s with a loudness (ReplayGain) tag froze the whole machine. The tag
  now works.
- A file ending in an old-style (ID3v1) tag reported an error instead of a
  clean end.
- Two players can play at the same time.
- Damaged or hostile files fail cleanly instead of crashing (the 2017
  libmad security fixes). Good files play exactly as before.

The full list is in [`CHANGELOG.md`](CHANGELOG.md)

## Building

From the `source/` folder:

```sh
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD":/work -w /work \
  amigadev/crosstools@sha256:bb1009774fb702deb6cb599335aa16f6322b3b8b2d19735cf495baa911643d5b \
  make
```

builds `mpega.library` (the Hi-Fi edition), `mpega.library-hifi-forced` and
`mpega.library-bugfix-only` (individually: `make mpega.library_020_hifi`,
`_020_hifi_forced`, `_020_bugfix`). The image holds the amiga-gcc cross
toolchain with GCC 16.2.1b, GNU make and `python3` (every build checks the
linked library for the stack-swap defect). The build stops with any other
GCC: with gcc 6.5 the Hi-Fi editions need about 30 % more CPU. The editions
differ in build flags only: the Bugfix edition uses `FPM_DEFAULT` /
`OPT_SPEED` / `OPT_SSO`, the Hi-Fi editions `FPM_64BIT` + `OPT_ACCURACY`,
the Hi-Fi forced edition adds `MPEGA_FORCE_HIFI`. The Hi-Fi editions also
carry a second copy of the decoding code, built for the 68060 with
`MPEGA_060INT`, which they run when they start on a 68060. Only AmigaOS 3 is
built; the 2004 PPC, OS4, AROS and 040 targets were removed.

Tests: `make check` runs the host regression harness, `make check-m68k`
runs the built libraries under vamos. See [`source/tests/README.md`](source/tests/README.md)

## Repository layout

| Path | What |
|:---:|:---:|
| `source/src/library_init.c/.h`, `source/src/library_base.h` | Library boilerplate / init |
| `source/src/wrap_mpega.c/.h` | The mpega API wrapper over libmad |
| `source/src/support.c` | Memory allocation |
| `source/mad/` | Robert Leslie's libmad 0.15.1b plus the hardening upstream folded in at 0.16.0, modified for 68k |
| `source/src/mpega.fd` | Library FD (function table, register arguments) |
| `source/Makefile` | Build of the three editions |
| `source/include_aros/libraries/mpega.h` | The public API header |
| `images/` | Box art for the README and the archive |
| `source/original-archives/` | Pristine upstream archives, byte for byte |
| `source/tests/` | Regression harness, fixtures and the on-Amiga benchmark |

## Credits & Licence

This library builds on the work of these authors:

- **Stephane Tavenard**: the original mpega.library (1999)
- **Sigbjørn Skjæret (CISC)**: the libmad-based clone (2004)
- **Robert Leslie**: libmad (in [`source/mad/`](source/mad/))
- **Jarmo Laakkonen**: WarpOS version (2004)
- **Stephan Rupprecht**: OS4 version (2004)
- **Georg Steger**: AROS i386 port (2006)

Their sources are kept byte for byte under `source/original-archives/`:
`mpega_libmad.lha` (the 7th release, 68k/PPC/OS4/MorphOS) and
`mpega_libmad.i386.tar.bz2` (the AROS port, whose 68k path is identical).

Versions 3.x by Ján Zahurančík / AmiKit<br>
AmiKit - Modern Retro Amiga Experience, https://amikit.amiga.sk

Thanks to **Midwan**, for the initial analysis of the first builds and his
suggestions, which set the direction of the whole effort, to **Philipp
Lonke**, **Falcon_11** and **Amigafan**, for beta testing, and others who
helped make this happen.

Licensed under the **GNU GPL v2** (because libmad is GPL). See
[`COPYING`](COPYING), [`source/mad/COPYRIGHT`](source/mad/COPYRIGHT) and
[`source/mad/CREDITS`](source/mad/CREDITS)

## Disclaimer

THIS SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED. YOU USE IT AT YOUR OWN RISK. THE AUTHORS ARE NOT LIABLE FOR ANY
DAMAGE OR LOSS OF DATA THAT ITS USE MAY CAUSE.
