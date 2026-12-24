/*
 * decode_ref: decodes a file on the host with the sources of the library, the way
 * a player does. Writes 16-bit little-endian stereo and prints what the library
 * says about the file. run.sh keeps the hashes of both.
 *
 *   decode_ref <in> <out.pcm> [--mode=decode|seek|loop] [--quality=0|1|2]
 *              [--freqdiv=N] [--freqmax=N] [--mono] [--bufsize=N] [--scale=N]
 *              [--hook=1|2] [--openbytes] [--shortread=N] [--failread=N] [--seekfail]
 *              [--nocheck] [--failfirst] [--reads] [--dsp060] [--noright]
 *              [--seekms=N] [--monoq=N] [--monodiv=N] [--carryon]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <exec/types.h>
#include <libraries/mpega.h>

#include "wrap_mpega.h"

#define MAX_FRAMES 100000   /* stops a decoder that never ends */

/* --shortread: the most a Read() returns, 0 = all */
extern LONG shim_max_read;
extern LONG shim_bytes_read;	/* --openbytes: bytes read by the open */
extern LONG shim_fail_read;	/* the Nth Read() from now fails once */
extern LONG shim_reads;		/* --reads: number of Read() calls */
#if defined(FPM_64BIT)
extern int mpega_dsp060;	/* --dsp060: the code for the 68060 */
#endif

/* --hook=N: read through a bs_access hook, which says stream_size 0 (1) or the real
   size (2) */
static int   hook_mode = 0;
static FILE *hook_file;
static LONG  hook_size;     /* no read may ask for more */

/* as CALLHOOK in the shim calls it */
static IPTR hook_entry(APTR hook, APTR object, APTR message, APTR base)
{
    MPEGA_ACCESS *a = (MPEGA_ACCESS *)message;
    size_t        n;

    (void)hook; (void)object; (void)base;

    switch (a->func) {
    case MPEGA_BSFUNC_OPEN:
        if (!(hook_file = fopen(a->data.open.stream_name, "rb"))) return 0;
        hook_size = a->data.open.buffer_size;
        a->data.open.stream_size = 0;
        if (hook_mode == 2 && fseek(hook_file, 0, SEEK_END) == 0) {
            a->data.open.stream_size = (LONG)ftell(hook_file);
            fseek(hook_file, 0, SEEK_SET);
        }
        return 1;                                   /* any non-zero handle */
    case MPEGA_BSFUNC_READ:
        if (a->data.read.num_bytes > hook_size) return (IPTR)-1;
        n = (size_t)a->data.read.num_bytes;
        if (shim_max_read > 0 && n > (size_t)shim_max_read) n = (size_t)shim_max_read;
        n = fread(a->data.read.buffer, 1, n, hook_file);
        return (n == 0 && ferror(hook_file)) ? (IPTR)-1 : (IPTR)n;
    case MPEGA_BSFUNC_SEEK:
        return fseek(hook_file, a->data.seek.abs_byte_seek_pos, SEEK_SET) == 0 ? 0 : (IPTR)-1;
    case MPEGA_BSFUNC_CLOSE:
        if (hook_file) fclose(hook_file);
        hook_file = NULL;
        return 0;
    }
    return 0;
}

static struct Hook bs_hook = { { NULL, NULL }, (ULONG (*)())hook_entry, NULL, NULL };

static void put_le16(FILE *f, WORD v)
{
    unsigned int u = (unsigned int)(unsigned short)v;
    fputc((int)( u        & 0xFF), f);
    fputc((int)((u >> 8)  & 0xFF), f);
}

static LONG opt_int(const char *arg, const char *key, LONG dflt, int *seen)
{
    size_t klen = strlen(key);
    if (strncmp(arg, key, klen) == 0) { *seen = 1; return (LONG)strtol(arg + klen, NULL, 10); }
    return dflt;
}

int main(int argc, char **argv)
{
    MPEGA_CTRL    ctrl;
    MPEGA_STREAM *stream;
    WORD          left[MPEGA_PCM_SIZE], right[MPEGA_PCM_SIZE];
    WORD         *pcm[MPEGA_MAX_CHANNELS];
    FILE         *out;
    const char   *mode = "decode";
    LONG          quality = MPEGA_QUALITY_HIGH;
    LONG          freqdiv = 1, freqmax = 48000, bufsize = 0, scale = 0;
    LONG          seekms = -1;      /* -1 = a third of the way in */
    LONG          monoq = -1, monodiv = -1;   /* mono output differs from stereo when >= 0 */
    int           force_mono = 0, openbytes = 0, reads = 0, retry = 0, seekfail = 0, nocheck = 0, failfirst = 0, looped = 0, noright = 0, seen, i;
    LONG          failread = 0;     /* --failread=N: the Nth Read() after the open fails once */
    long          frames = 0, samples = 0;
    long          errors = -1;      /* --carryon: count errors and decode on */
    LONG          n, last_error = 0;

    if (argc < 3) {
        fprintf(stderr, "usage: %s <in> <out.pcm> [options]\n", argv[0]);
        return 2;
    }

    for (i = 3; i < argc; i++) {
        seen = 0;
        if (strncmp(argv[i], "--mode=", 7) == 0)   { mode = argv[i] + 7; continue; }
        if (strcmp(argv[i], "--mono") == 0)        { force_mono = 1; continue; }
        if (strcmp(argv[i], "--openbytes") == 0)   { openbytes = 1; continue; }
        if (strcmp(argv[i], "--reads") == 0)       { reads = 1; continue; }
        if (strcmp(argv[i], "--noright") == 0)     { noright = 1; continue; }
        if (strcmp(argv[i], "--seekfail") == 0)    { seekfail = 1; continue; }
        if (strcmp(argv[i], "--nocheck") == 0)     { nocheck = 1; continue; }
        if (strcmp(argv[i], "--failfirst") == 0)   { failfirst = 1; continue; }
        if (strcmp(argv[i], "--carryon") == 0)     { errors = 0; continue; }
#if defined(FPM_64BIT)
        if (strcmp(argv[i], "--dsp060") == 0)      { mpega_dsp060 = 1; continue; }
#endif
        quality = opt_int(argv[i], "--quality=", quality, &seen); if (seen) continue;
        freqdiv = opt_int(argv[i], "--freqdiv=", freqdiv, &seen); if (seen) continue;
        freqmax = opt_int(argv[i], "--freqmax=", freqmax, &seen); if (seen) continue;
        bufsize = opt_int(argv[i], "--bufsize=", bufsize, &seen); if (seen) continue;
        scale   = opt_int(argv[i], "--scale=",   scale,   &seen); if (seen) continue;
        hook_mode = (int)opt_int(argv[i], "--hook=", hook_mode, &seen); if (seen) continue;
        shim_max_read = opt_int(argv[i], "--shortread=", shim_max_read, &seen); if (seen) continue;
        failread = opt_int(argv[i], "--failread=", failread, &seen); if (seen) { retry = 1; continue; }
        seekms  = opt_int(argv[i], "--seekms=",  seekms,  &seen); if (seen) continue;
        monoq   = opt_int(argv[i], "--monoq=",   monoq,   &seen); if (seen) continue;
        monodiv = opt_int(argv[i], "--monodiv=", monodiv, &seen); if (seen) continue;
        fprintf(stderr, "unknown option: %s\n", argv[i]);
        return 2;
    }

    memset(&ctrl, 0, sizeof(ctrl));
    ctrl.bs_access          = hook_mode ? &bs_hook : NULL;   /* NULL = dos.library path */
    ctrl.check_mpeg         = !nocheck;     /* --nocheck: open even without a frame */
    ctrl.stream_buffer_size = bufsize;

    ctrl.layer_1_2.force_mono      = (WORD)force_mono;
    ctrl.layer_1_2.mono.freq_div   = (WORD)freqdiv;
    ctrl.layer_1_2.mono.quality    = (WORD)quality;
    ctrl.layer_1_2.mono.freq_max   = freqmax;
    ctrl.layer_1_2.stereo          = ctrl.layer_1_2.mono;
    if (monoq >= 0)   ctrl.layer_1_2.mono.quality  = (WORD)monoq;
    if (monodiv >= 0) ctrl.layer_1_2.mono.freq_div = (WORD)monodiv;
    ctrl.layer_3                   = ctrl.layer_1_2;

    if (!(out = fopen(argv[2], "wb"))) {
        fprintf(stderr, "cannot write %s\n", argv[2]);
        return 2;
    }

    shim_fail_read = failfirst;     /* --failfirst: the open's first Read() fails once */
    stream = WRAP_MPEGA_open(argv[1], &ctrl, NULL);
    if (!stream) {
        printf("OPEN_FAILED\n");
        fclose(out);
        return 1 + (hook_file != NULL);     /* 2, and 1 below: the hook was not told to close */
    }

    if (openbytes) printf("openbytes=%ld\n", (long)shim_bytes_read);
    shim_fail_read = failread;
    if (scale) WRAP_MPEGA_scale(stream, scale);

    printf("open norm=%d layer=%d mode=%d bitrate=%d freq=%ld ch=%d "
           "ms=%lu dec_ch=%d dec_q=%d dec_freq=%ld\n",
           (int)stream->norm, (int)stream->layer, (int)stream->mode,
           (int)stream->bitrate, (long)stream->frequency, (int)stream->channels,
           (unsigned long)stream->ms_duration, (int)stream->dec_channels,
           (int)stream->dec_quality, (long)stream->dec_frequency);

    pcm[0] = left;

    while (frames < MAX_FRAMES) {
        /* --noright: one channel goes out, five frames of every ten */
        pcm[1] = (noright && frames % 10 < 5) ? NULL : right;
        n = WRAP_MPEGA_decode_frame(stream, pcm, NULL);

        /* --failread: try once more */
        if (n == MPEGA_ERR_BADVALUE && retry) { retry = 0; continue; }
        if (n < 0 && n != MPEGA_ERR_EOF && errors >= 0 && errors < MAX_FRAMES) { errors++; continue; }

        /* --mode=loop: play it twice */
        if (n == MPEGA_ERR_EOF && !looped && strcmp(mode, "loop") == 0) {
            looped = 1;
            printf("loop rc=%ld\n", (long)WRAP_MPEGA_seek(stream, 0, NULL));
            continue;
        }
        if (n <= 0) { last_error = n; break; }

        for (i = 0; i < n; i++) {
            put_le16(out, left[i]);
            put_le16(out, (stream->dec_channels == 1 || !pcm[1]) ? left[i] : right[i]);
        }

        frames++;
        samples += n;

        /* --mode=seek: one jump after ten frames */
        if (seekfail && frames == 10) shim_fail_read = 1;
        if (strcmp(mode, "seek") == 0 && frames == 10) {
            ULONG target = (seekms >= 0) ? (ULONG)seekms : (stream->ms_duration / 3);
            LONG  sr = WRAP_MPEGA_seek(stream, target, NULL);
            ULONG pos = 0;
            WRAP_MPEGA_time(stream, &pos);
            printf("seek to=%lu rc=%ld now=%lu\n",
                   (unsigned long)target, (long)sr, (unsigned long)pos);
            if (sr < 0 && !seekfail) break;
        }
    }

    {
        ULONG pos = 0;
        WRAP_MPEGA_time(stream, &pos);
        printf("done frames=%ld samples=%ld last=%ld end_ms=%lu\n",
               frames, samples, (long)last_error, (unsigned long)pos);
    }
    if (reads) printf("reads=%ld\n", (long)shim_reads);
    if (errors >= 0) printf("errors=%ld\n", errors);

    WRAP_MPEGA_close(stream, NULL);
    fclose(out);

    if (frames >= MAX_FRAMES) {
        fprintf(stderr, "ABORT: frame cap reached, possible zero-progress loop\n");
        return 3;
    }
    return hook_file != NULL;
}
