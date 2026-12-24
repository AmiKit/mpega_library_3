# mpegabench

Shows how fast mpega.library decodes on your Amiga. `make bench` builds it (with
amiga-gcc).

```
mpegabench Music.mp3            # stereo, 3 passes
mpegabench Music.mp3 5          # 5 passes
mpegabench Music.mp3 3 mono     # both channels mixed into one
mpegabench Music.mp3 3 half     # low quality at half the rate (quart: a quarter)
```

It opens `LIBS:mpega.library` and prints its version. To compare two builds, run
it with one, install the other one and run it again: the same Amiga, the same
file, nothing else running.

```
library : mpega.library 3.2 (05.12.26) [Hi-Fi] [64bit] ...
file    : Music.mp3
mode    : stereo, full rate, 3 passes
  pass 1: 214 ticks (4.28 s)
  pass 2: 211 ticks (4.22 s)
  pass 3: 213 ticks (4.26 s)

frames  : 3841
audio   : 100304 ms
elapsed : 4220 ms (best of 3)
realtime: 23.76x
```

`realtime` is seconds of music per second. Below `1.00x` the Amiga is too slow to
play the file. The clock counts in 1/50 s, so use a file of at least a few
seconds, and a longer one when two builds differ by only a few percent.
