# Changelog

Fork of CISC's libmad-based `mpega.library` (7th release, 2004), turned into a
bugfixed, Hi-Fi decoder for **AmigaOS 3**, built with a modern
`m68k-amigaos-gcc` (amiga-gcc: gcc 6.5 up to 3.1, GCC 16 from 3.2). Dates are
2026. The pristine upstream sources are preserved in `source/original-archives/`.

`make` in the GCC 16 image (README, Building) builds `mpega.library` (the
Hi-Fi edition) / `mpega.library-hifi-forced` / `mpega.library-bugfix-only`
(copy the chosen one to `LIBS:` as `mpega.library`).

---

## Version 3.2

- The Hi-Fi edition is now as fast as the non-Hi-Fi editions, no kidding! I
  now recommend it to everyone whose Amiga ran the original libmad edition of
  mpega.library from 2004. The only exception is the 68060, see below.
- All three editions leave more CPU time for your other programs. Compared
  with 3.1, the Hi-Fi editions need about 25 % less and the Bugfix edition up
  to 9 % less. None of this costs any sound quality.
- Stereo MP3s played in mono now need only about half the CPU time.
- Hi-Fi on a 68060 is now more than 25 times faster. Before, it was painfully
  slow there. This CPU has to emulate 64-bit multiplications in software
  (until now, I had no chance to test it on a 68060). The library now detects
  a 68060 and runs separate code built on 16-bit multiplications. It works
  with or without an FPU. Full quality still takes nearly all the power of a
  50 MHz 68060. So if precise sound isn't your priority, on a 68060 CPU
  install the Bugfix edition instead. It is much faster there.
- Fixed distorted sound at half or a quarter of the sample rate, which a
  player can ask for to save CPU time. It now needs a third to a half less.
- Fixed loudness (ReplayGain) tags that did nothing in mono MP3s and in MP3s
  at 24 kHz or less.
- Fixed the highest tones of some low-bitrate MP3s playing on the wrong side.
- Fixed bursts of noise in damaged MP3s, at the end of songs with a PNG cover
  picture in an APE tag, and after a jump in a track played from a network or
  a pipe. A damaged MP3 now gives only a short gap or a click.
- Fixed inaccurate jumps in many variable bitrate (VBR) MP3s. They landed
  only on whole percents of the song, so a short jump ahead could leave you
  where you were.
- Fixed 16 KB of memory that stayed taken on AmigaOS 3.0 and 3.1 after you
  closed the player.
- Fixed a long wait in files with empty space or an APE tag after the song.
  On a slow Amiga, it took minutes.
- Fixed the high CPU load of the Bugfix edition on a 68060 when the volume
  was not 100 % or the MP3 had a loudness (ReplayGain) tag.
- Fixed a tiny bit of music missing at the start of some songs.

## Version 3.1

- Jumping around in a track no longer gives a short burst of noise right after
  the jump. The decoder used to play a few leftover scraps from where you had
  been before.
- Tracks cut from a longer recording, and internet radio streams, no longer
  start with a short burst of noise or an error.
- MP3s with a small ID3 tag now show the right length, and jumping in them lands
  where you asked.
- Volume control and ReplayGain now work at low and medium quality too. Before,
  the library quietly ignored them unless the player asked for high quality.
- The Bugfix edition no longer crackles on loud passages when the volume is
  turned up high or ReplayGain boosts a quiet track; it clips cleanly
  instead.
- At 100 % volume the library no longer runs its volume code on every sample
  when there is nothing to change (no ReplayGain in the file), which saves CPU
  time.
- MP3s with a broken VBR header no longer show a length of 0:00, and seeking in
  them no longer jumps straight to the end.
- Streams that switch from mono to stereo (a mono jingle before a stereo song,
  for example) no longer play the stereo part at double speed when the player
  uses different settings for mono and stereo.
- At low quality, the library now always respects the highest playback rate the
  player asks for.
- Jumping in VBR MP3s without a seek table now lands close to where you asked.
  A quiet start used to send the jump far too early.
- MP3s with two tags in front (some taggers put a new one before the old one)
  now open. Before, a big second tag, such as cover art, stopped them from
  opening.
- When a player streams a file, its length now comes out right even with cover
  art in front, and a stream of unknown size no longer shows a length of about
  74 hours.
- If a read fails for a moment, such as a network hiccup, playback carries on
  from the right place instead of playing a scrap of old audio, also right
  after a jump.
- Players that open files without checking them first now play files with some
  junk in front, or whose first read fails, instead of stopping with an error.
- Opening a track takes a little less time on slow Amigas.
- A track that ends in an ID3v1 tag now ends cleanly also when the player
  streams it in small pieces (network, `PIPE:`). Before, it sometimes ended
  with an error, depending on where the last piece cut the tag.
- Two MP3s joined into one file (an audiobook or a mix made with `cat`, for
  example) now play to the end. Before, a player that stops on an error
  stopped after the first part.
- Jumping past the end of a track without a seek table now reports the time
  it reached (the end), not the one asked for.
- MP3s that decode louder than full scale (a loud track made louder with
  MP3Gain, for example) no longer crackle in the Hi-Fi editions: they clip
  cleanly up to about three times full scale. Before, from about twice full
  scale, loud samples wrapped around. The Bugfix edition keeps the original
  limit of about twice full scale.
- The Hi-Fi editions are much faster, with the same accuracy: 2 to 3 times
  as fast as 3.0 in emulation. The Bugfix edition is unchanged.

## Version 3.0 (25 July 2026, shipped only with AmiKit X13.1)

- Three editions from one source tree: the Bugfix edition (the
  speed-optimized decode of the original libmad edition of mpega.library
  from 2004), the Hi-Fi edition (a
  full-precision decode that still follows the player's settings) and the
  Hi-Fi forced edition (always the highest quality).
- The Bugfix edition decodes as fast as the original libmad edition of
  mpega.library from 2004, version 2.4 (faster in emulation).
- Players with a small stack (the AmigaDOS default is 4000 bytes) no longer
  crash the library.
- Streams read in short pieces (network, PIPE:, serial, CD) now play to the
  end. Before, they stopped almost at once.
- Every track now plays its last fraction of a second, and its length is no
  longer one frame short.
- Mono now mixes both channels. Before, the right channel was thrown away.
- Jumps now land on the exact position, not on a whole second. A jump within
  the first second used to restart the track.
- Jumping into the middle of some files no longer reports an error on
  intact audio.
- Files under 2 KB now open, and some ID3v2 tag sizes no longer corrupt
  memory.
- MP3s with a LAME ReplayGain tag no longer freeze the whole machine.
- A file that ends in an ID3v1 tag now ends cleanly instead of with an error.
- Two players can decode at the same time.
- Damaged or hostile MP1, MP2 and MP3 files can no longer make the decoder
  read past the end of a frame (the 2017 libmad vulnerabilities
  CVE-2017-8372, 8373 and 8374).
