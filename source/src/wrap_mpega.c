#include "wrap_mpega.h"

#include <proto/dos.h>
#include <stdlib.h>
#include <string.h>

/* mad/fixed.h takes the type of mad_fixed_t from it */
#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "audio.h"
#include "stream.h"
#include "frame.h"
#include "synth.h"
#include "resample.h"
#include "timer.h"
#include "tag.h"

#if defined(FPM_64BIT)
#include "dsp060.h"

/* Set by LibInit from AttnFlags: the 68060 runs the copy in dsp060.h. */
int mpega_dsp060;

#define SYNTH_FRAME(s, f)	(mpega_dsp060 ? mad_synth_frame_060(s, f) : mad_synth_frame(s, f))
#define RESAMPLE_BLOCK(r, n, in, out)	(mpega_dsp060 ? resample_block_060(r, n, in, out) : resample_block(r, n, in, out))
#else
#define SYNTH_FRAME	mad_synth_frame
#define RESAMPLE_BLOCK	resample_block
#endif

#define DEFAULT_BUFFER_SIZE 8192

typedef struct
{
	MPEGA_STREAM pub;	/* what the player gets */

	BPTR fh;
	UBYTE *buffer;
	ULONG streamsize;
	ULONG streamskip;

	MPEGA_ACCESS access;

	/* for the stack swap, see library_base.h; NULL until a call needs it */
	APTR swapblk;

	struct mad_stream stream;
	struct mad_frame frame;
	struct mad_synth synth;

	struct tag tag;
	mad_timer_t timer;

	struct audio_dither dither[2];

	mad_fixed_t gain;
	mad_fixed_t replaygain;

	struct resample_state resample[2];
	mad_fixed_t resampled[1152];	/* one channel at a time */

	/* No multiple of 4, so it comes last: a misaligned long costs a 68020 two
	   reads. */
	MPEGA_CTRL ctrl;	/* the player's, its values put in range */

	/* the frame header SetStreamOptions() last ran for, 0 at first */
	WORD cfg_layer;
	WORD cfg_channels;
	LONG cfg_frequency;

	/* the guard bytes behind the last frame are in the buffer */
	WORD eof_flushed;

	/* Set by the open, a seek and a damaged header until a frame decodes: errors
	   on the way are skipped. The search can take music for a header, and the bit
	   reservoir lies behind us. */
	WORD post_seek;

	/* streamsize is not InitDecoder()'s guess */
	WORD size_known;

	/* the average bitrate, for a seek without a TOC; 0 when not known */
	WORD open_kbps;
} DecHandle;

#ifdef __AROS__
#include <aros/asmcall.h>
#define CALLHOOK(hook, object, message, base) 	     \
    AROS_UFC4(IPTR, ((struct Hook *) hook)->h_Entry, \
    	AROS_UFCA(struct Hook *, hook, A0), 	     \
	AROS_UFCA(APTR, object, A2),	    	     \
	AROS_UFCA(APTR, message, A1),	    	     \
	AROS_UFCA(APTR, base, A4))
#else
/* The hook may change a0 and a1. gcc wants no clobbered operands, so they are
   in-out. */
#define CALLHOOK(hook, object, message, base) \
({ register ULONG ret __asm("d0"); \
	register struct Hook *_hook __asm("a0") = hook; \
	register APTR _object __asm("a2") = object; \
	register APTR _message __asm("a1") = message; \
	register APTR _base __asm("a4") = base; \
	__asm volatile ("movel a0@(8:W),a3\n\t" "jsr a3@" : "=r" (ret), "+r" (_hook), "+r" (_message) : "r" (_object), "r" (_base) : "d1", "a3", "cc", "memory"); \
	ret; \
})
#endif


static void SetStreamValues(MPEGA_STREAM *mpega_stream, struct mad_header *header)
{
	mpega_stream->mode = 3 - header->mode;	/* libmad counts them backwards */
	mpega_stream->norm = ((header->flags & MAD_FLAG_LSF_EXT) ? 2 : 1);
	mpega_stream->layer = header->layer;
	mpega_stream->bitrate = header->bitrate / 1000;
	mpega_stream->frequency = header->samplerate;
	mpega_stream->channels = ((header->mode == MAD_MODE_SINGLE_CHANNEL) ? 1 : 2);

	mpega_stream->private_bit = ((header->private_bits & MAD_PRIVATE_HEADER) ? 1 : 0);
	mpega_stream->copyright = ((header->flags & MAD_FLAG_COPYRIGHT) ? 1 : 0);
	mpega_stream->original = ((header->flags & MAD_FLAG_ORIGINAL) ? 1 : 0);
}

static void ClearStreamValues(MPEGA_STREAM *mpega_stream)
{
	/* Dummy values */
	mpega_stream->mode = MPEGA_MODE_J_STEREO;
	mpega_stream->norm = 1;
	mpega_stream->layer = 3;
	mpega_stream->bitrate = 128;
	mpega_stream->frequency = 44100;
	mpega_stream->channels = 2;
	mpega_stream->ms_duration = 1000;

	mpega_stream->dec_channels = 2;
	mpega_stream->dec_quality = 2;
	mpega_stream->dec_frequency = 44100;
}

/* The sample rate: libmad's options, the resampler, dec_frequency. Not for every
   frame, resample_init() clears what the resampler keeps between them. */
static void ConfigureOutput(MPEGA_STREAM *mpega_stream, MPEGA_OUTPUT *output, DecHandle *dechandle)
{
	LONG freq = mpega_stream->frequency, rate = freq;
	LONG div = output->freq_div;

	/* A divider has to leave more than 8000 Hz; without one, freq_max decides. */
	if (div == 4 && freq / 4 <= 8000) div = 2;
	if (div == 2 && freq / 2 <= 8000) div = 0;

	if (div) rate = freq / div;
	else
	{
		div = 1;

		if (freq > output->freq_max)
		{
			rate = output->freq_max;

			/* Low quality resamples from half or a quarter of the source rate. */
			if (output->quality == 0) div = (freq >= 4 * rate) ? 4 : (freq >= 2 * rate) ? 2 : 1;
		}
	}

	/* libmad does the exact part of the division, the resampler the rest. The
	   subbands above half of the output rate are left out. This clears
	   IGNORECRC, SetStreamOptions() sets it again. */
	mad_stream_options(&dechandle->stream, MAD_OPTION_DROP(32 - 32 * rate / freq) |
		((div == 4) ? MAD_OPTION_QUARTSAMPLERATE : (div == 2) ? MAD_OPTION_HALFSAMPLERATE : 0));

	/* Equal rates give a ratio of 1, no resampling. */
	resample_init(&dechandle->resample[0], freq / div, rate);
	resample_init(&dechandle->resample[1], freq / div, rate);

	mpega_stream->dec_frequency = rate;
}

static void SetStreamOptions(MPEGA_STREAM *mpega_stream, MPEGA_CTRL *ctrl, DecHandle *dechandle)
{
	MPEGA_LAYER *layer = ((mpega_stream->layer == 3) ? (&ctrl->layer_3) : (&ctrl->layer_1_2));
	MPEGA_OUTPUT *output;

	if (layer->force_mono || mpega_stream->channels == 1)
	{
		output = &layer->mono;
		mpega_stream->dec_channels = 1;
	} else {
		output = &layer->stereo;
		mpega_stream->dec_channels = 2;
	}

	/* the output depends on the frame header alone */
	if (mpega_stream->layer     != dechandle->cfg_layer ||
	    mpega_stream->channels  != dechandle->cfg_channels ||
	    mpega_stream->frequency != dechandle->cfg_frequency)
	{
		dechandle->cfg_layer     = mpega_stream->layer;
		dechandle->cfg_channels  = mpega_stream->channels;
		dechandle->cfg_frequency = mpega_stream->frequency;

		ConfigureOutput(mpega_stream, output, dechandle);

		/* The reduced synthesis leaves gaps in its filter: old sound would play
		   at another rate. */
		if ((dechandle->frame.options ^ dechandle->stream.options) & (MAD_OPTION_HALFSAMPLERATE | MAD_OPTION_QUARTSAMPLERATE))
			mad_synth_mute(&dechandle->synth);

		/* the synthesis of this frame reads the copy */
		dechandle->frame.options = dechandle->stream.options;
	}

	if (layer->force_mono)
		dechandle->stream.options |= MAD_OPTION_MONO;

#ifdef MPEGA_FORCE_HIFI
	mpega_stream->dec_quality = output->quality;

	/* any file plays, as at the lower qualities */
	dechandle->stream.options |= MAD_OPTION_IGNORECRC;
#else
	if ((mpega_stream->dec_quality = output->quality) < 2)
		dechandle->stream.options |= MAD_OPTION_IGNORECRC;
#endif
}

/* The bytes of audio. A guessed streamsize can be below streamskip. */
static ULONG AudioBytes(DecHandle *dechandle)
{
	return (dechandle->streamsize > dechandle->streamskip)
		 ? (dechandle->streamsize - dechandle->streamskip) : 0;
}

/* Divides first: bytes * 8 overflows on a long file. */
static ULONG AudioMs(ULONG bytes, ULONG kbps)
{
	if (kbps == 0) kbps = 8;

	return (bytes / kbps) * 8 + ((bytes % kbps) * 8) / kbps;
}

static ULONG CheckID3(UBYTE *buffer)
{
	ULONG size = 0;

	if (buffer[0]=='I' && buffer[1]=='D' && buffer[2]=='3' && buffer[3]<0xFF && buffer[4]<0xFF && buffer[6]<0x80 && buffer[7]<0x80 && buffer[8]<0x80 && buffer[9]<0x80)
	{
		size = 10 + (((buffer[6] & 0x7F) << 21) | ((buffer[7] & 0x7F) << 14) | ((buffer[8] & 0x7F) << 7) | (buffer[9] & 0x7F));

		if (buffer[5] & 0x10)
			size += 10;
	}

	return size;
}

static LONG ReadFunc(DecHandle *dechandle, UBYTE *buffer, LONG len, APTR a4base)
{
	MPEGA_CTRL *ctrl = &dechandle->ctrl;
	LONG bytes;

	if (ctrl->bs_access == NULL)
	{
		bytes = Read(dechandle->fh, buffer, len);
	} else {
		MPEGA_ACCESS *access = &dechandle->access;

		access->func = MPEGA_BSFUNC_READ;
		access->data.read.buffer = buffer;
		access->data.read.num_bytes = len;

		bytes = CALLHOOK(ctrl->bs_access, (APTR)dechandle->fh, access, a4base);
	}

	return (bytes > len) ? len : bytes;	/* a hook may claim more than fits */
}

/*
 * Reads on until DEFAULT_BUFFER_SIZE bytes are there. After a short read (PIPE:,
 * network) libmad may have too little to tell a frame from music that looks like
 * one. Not the whole buffer, a slow stream would take too long for that.
 */
static LONG TopUp(DecHandle *dechandle, LONG bytes, APTR a4base)
{
	while (bytes < DEFAULT_BUFFER_SIZE)
	{
		LONG got = ReadFunc(dechandle, dechandle->buffer + bytes, DEFAULT_BUFFER_SIZE - bytes, a4base);

		if (got <= 0) break;
		bytes += got;
	}

	return bytes;
}

/* 10^(t/200) for t tenth-dB in Q28, without an FPU: one factor per bit of t, which
   is held to -1750..+180, as Q28 ends at 8.0 */
static const mad_fixed_t rg_pos[8] = {
	0x102F6DF0,	/* 10^(+1/200) */
	0x105F6879,	/* 10^(+2/200) */
	0x10C109DD,	/* 10^(+4/200) */
	0x118B2CB9,	/* 10^(+8/200) */
	0x133C79A2,	/* 10^(+16/200) */
	0x17208574,	/* 10^(+32/200) */
	0x216DC1C8,	/* 10^(+64/200) */
	0x45D7B041,	/* 10^(+128/200) */
};
static const mad_fixed_t rg_neg[11] = {
	0x0FD11D0D,	/* 10^(-1/200) */
	0x0FA2C37F,	/* 10^(-2/200) */
	0x0F47A64E,	/* 10^(-4/200) */
	0x0E9798AE,	/* 10^(-8/200) */
	0x0D4EE787,	/* 10^(-16/200) */
	0x0B11BD5A,	/* 10^(-32/200) */
	0x07A87807,	/* 10^(-64/200) */
	0x03AA56E2,	/* 10^(-128/200) */
	0x00D6F60D,	/* 10^(-256/200) */
	0x000B4805,	/* 10^(-512/200) */
	0x000007F4,	/* 10^(-1024/200) */
};

static mad_fixed_t ReplayGainFixed(LONG t)
{
	const mad_fixed_t *tab = rg_pos;
	mad_fixed_t gain = MAD_F_ONE;
	int i;

	if (t < 0)
	{
		t = -t;
		tab = rg_neg;
	}

	/* in this order no product leaves Q28 */
	for (i = 0; t; t >>= 1, i++)
		if (t & 1)
			gain = (mad_fixed_t)(((long long)gain * tab[i]) >> 28);

	return gain;
}

static LONG InitDecoder(MPEGA_STREAM *mpega_stream, MPEGA_CTRL *ctrl, APTR a4base)
{
	DecHandle *dechandle = (DecHandle *) mpega_stream->handle;
	UBYTE const *first = NULL;
	ULONG skip;
	LONG bytes;

	ClearStreamValues(mpega_stream);

	mad_stream_init(&dechandle->stream);
	mad_frame_init(&dechandle->frame);
	mad_synth_init(&dechandle->synth);

	tag_init(&dechandle->tag);
	dechandle->gain = dechandle->replaygain = MAD_F_ONE;

	bytes = ReadFunc(dechandle, dechandle->buffer, ctrl->stream_buffer_size, a4base);

	if (bytes <= 0)
	{
		if (ctrl->check_mpeg) return 0;

		/* Force MAD_ERROR_BUFLEN on first decode */
		bzero(dechandle->buffer, MAD_BUFFER_GUARD);
		mad_stream_buffer(&dechandle->stream, dechandle->buffer, 0);

		/* check_mpeg 0: open anyway */
		dechandle->post_seek = 1;

		return 1;
	}

	/* first, because the header of a tag may come in pieces */
	bytes = TopUp(dechandle, bytes, a4base);

	dechandle->streamskip = skip = (bytes >= 10) ? CheckID3(dechandle->buffer) : 0;
	dechandle->size_known = (dechandle->streamsize != 0);
	if (dechandle->streamsize == 0) dechandle->streamsize = ((bytes > skip) ? (bytes) : (skip));

	/* Drop the ID3v2 tags: some programs put a new one in front of the old one,
	   and cover art can fill the whole buffer. */
	while (skip)
	{
		LONG drop = (skip < bytes) ? skip : bytes, got;

		skip -= drop;
		bytes -= drop;
		bcopy(dechandle->buffer + drop, dechandle->buffer, bytes);

		/* a tag longer than it says leaves its rest in front of the music */
		got = ReadFunc(dechandle, dechandle->buffer + bytes, ctrl->stream_buffer_size - bytes, a4base);
		if (got > 0) bytes += got;

		bytes = TopUp(dechandle, bytes, a4base);
		if (!bytes) return 0;	/* the file ends in the tag */

		if (!skip) dechandle->streamskip += skip = (bytes >= 10) ? CheckID3(dechandle->buffer) : 0;
	}

	bzero(dechandle->buffer + bytes, MAD_BUFFER_GUARD);
	mad_stream_buffer(&dechandle->stream, dechandle->buffer, bytes);

	dechandle->stream.sync = 0;
	mad_stream_options(&dechandle->stream, MAD_OPTION_IGNORECRC);

	while (mad_frame_decode(&dechandle->frame, &dechandle->stream) == -1)
	{
		/* the first of the frames that only fill the bit reservoir */
		if (dechandle->stream.error != MAD_ERROR_BADDATAPTR) first = NULL;
		else if (!first) first = dechandle->stream.this_frame;

		if (MAD_RECOVERABLE(dechandle->stream.error)) continue;

		mad_stream_options(&dechandle->stream, 0);
		if (ctrl->check_mpeg || dechandle->streamsize <= bytes || dechandle->stream.error == MAD_ERROR_NOMEM) return 0;

		/* check_mpeg 0: open anyway, in the state of a normal open */
		dechandle->stream.md_len = 0;
		dechandle->post_seek = 1;

		return 1;
	}

	mad_stream_options(&dechandle->stream, 0);
	SetStreamValues(mpega_stream, &dechandle->frame.header);

	/* No flags: only LAME's name, in the free space of a plain frame. */
	if (tag_parse(&dechandle->tag, &dechandle->stream) == 0 && dechandle->tag.flags)
	{
		skip = dechandle->stream.next_frame - dechandle->buffer;
		dechandle->streamskip += skip;

		if (dechandle->tag.flags & TAG_LAME)
		{
			struct tag_rgain *rgain = &dechandle->tag.lame.replay_gain[0];

			/*** TODO: Skip Encoder Delay samples (tag.lame.start_delay) when decoding the first frames ***/

			/* music_length counts from this frame on */
			if (!dechandle->size_known && dechandle->tag.lame.music_length > (bytes+skip))
				dechandle->streamsize = dechandle->streamskip - (dechandle->stream.next_frame - dechandle->stream.this_frame) + dechandle->tag.lame.music_length;

			if (dechandle->tag.lame.replay_gain[1].name == TAG_RGAIN_NAME_AUDIOPHILE && dechandle->tag.lame.replay_gain[1].originator != TAG_RGAIN_ORIGINATOR_UNSPECIFIED)
				rgain = &dechandle->tag.lame.replay_gain[1];

			if ((rgain->name == TAG_RGAIN_NAME_RADIO || rgain->name == TAG_RGAIN_NAME_AUDIOPHILE) && rgain->originator != TAG_RGAIN_ORIGINATOR_UNSPECIFIED)
			{
#ifdef MPEGA_FORCE_HIFI
				/* no ReplayGain, only MPEGA_scale */
#else
				LONG tenthdb = (LONG)rgain->adjustment + 60;	/* 6.0 dB pregain */

				/* +18 dB is the Q28 ceiling */
				if (tenthdb > 180) tenthdb = 180;
				else if (tenthdb < -1750) tenthdb = -1750;

				dechandle->gain = dechandle->replaygain = ReplayGainFixed(tenthdb);
#endif
			}
		}
	} else {
		skip = (first ? first : dechandle->stream.this_frame) - dechandle->buffer;
		dechandle->streamskip += skip;

		mad_stream_buffer(&dechandle->stream, dechandle->buffer + skip, bytes - skip);
		mad_frame_mute(&dechandle->frame);
	}

	/* 0 or a negative count: not known, or damaged */
	if (dechandle->tag.flags & TAG_VBR && dechandle->tag.xing.flags & TAG_XING_FRAMES && (LONG)dechandle->tag.xing.frames > 0)
	{
		mad_timer_t total = dechandle->frame.header.duration;

		mad_timer_multiply(&total, dechandle->tag.xing.frames);
		mpega_stream->ms_duration = mad_timer_count(total, MAD_UNITS_MILLISECONDS);

		/* bytes * 8 / ms is kbit/s */
		mpega_stream->bitrate = AudioMs((dechandle->tag.xing.flags & TAG_XING_BYTES)
			? dechandle->tag.xing.bytes : AudioBytes(dechandle), mpega_stream->ms_duration);
	}
	else mpega_stream->ms_duration = AudioMs(AudioBytes(dechandle), mpega_stream->bitrate);

	dechandle->open_kbps = mpega_stream->bitrate;

	/* The first frame that plays must not decode from the bit reservoir of the
	   frames above. */
	dechandle->stream.md_len = 0;
	dechandle->post_seek = 1;

	SetStreamOptions(mpega_stream, ctrl, dechandle);

	return 1;
}

/* for library_init.c, which does not know DecHandle */
APTR WRAP_MPEGA_get_swapblk(MPEGA_STREAM *mpega_stream)
{
	return mpega_stream ? ((DecHandle *)mpega_stream->handle)->swapblk : NULL;
}

void WRAP_MPEGA_set_swapblk(MPEGA_STREAM *mpega_stream, APTR blk)
{
	if (mpega_stream) ((DecHandle *)mpega_stream->handle)->swapblk = blk;
}

static LONG ValidateFrequency(LONG freq)
{
	if (freq <= 0) return 48000;
	if (freq <= 8000) return 8000;
	if (freq <= 11025) return 11025;
	if (freq <= 12000) return 12000;
	if (freq <= 16000) return 16000;
	if (freq <= 22050) return 22050;
	if (freq <= 24000) return 24000;
	if (freq <= 32000) return 32000;
	if (freq <= 44100) return 44100;

	return 48000;
}

static void ValidateOutput(MPEGA_OUTPUT *out)
{
	if (out->freq_div < 0) out->freq_div = 0;
	if (out->freq_div > 2) out->freq_div = 4;
	if (out->quality < 0) out->quality = 0;
	if (out->quality > 2) out->quality = 2;
	out->freq_max = ValidateFrequency(out->freq_max);

#ifdef MPEGA_FORCE_HIFI
	/* only force_mono is left to the player */
	out->quality = MPEGA_QUALITY_HIGH;
	out->freq_div = 0;
	out->freq_max = 48000;
#endif
}

static void ValidateCtrl(MPEGA_CTRL *ctrl)
{
	if (ctrl->stream_buffer_size < DEFAULT_BUFFER_SIZE)
		ctrl->stream_buffer_size = DEFAULT_BUFFER_SIZE;

	ValidateOutput(&ctrl->layer_1_2.mono);
	ValidateOutput(&ctrl->layer_1_2.stereo);
	ValidateOutput(&ctrl->layer_3.mono);
	ValidateOutput(&ctrl->layer_3.stereo);
}

/*
 * One frame through the synthesis. force_mono mixes before it, so that it runs
 * once. Both channels get the mix: a damaged frame can leave the old samples in
 * place, to be mixed again. Halved first, the sum could overflow.
 */
static void Synthesize(DecHandle *dechandle)
{
	struct mad_frame *frame = &dechandle->frame;
	MPEGA_LAYER *layer = (frame->header.layer == MAD_LAYER_III) ? &dechandle->ctrl.layer_3 : &dechandle->ctrl.layer_1_2;

	if (layer->force_mono && frame->header.mode != MAD_MODE_SINGLE_CHANNEL)
	{
		int s, i;

		/* only the subbands that synth_half() and synth_quart() read */
		for (s = MAD_NSBSAMPLES(&frame->header); s--; )
		{
			mad_fixed_t *left = frame->sbsample[0][s];
			mad_fixed_t *right = frame->sbsample[1][s];

			for (i = (frame->options & MAD_OPTION_QUARTSAMPLERATE) ? 8 :
			         (frame->options & MAD_OPTION_HALFSAMPLERATE) ? 16 : 32; i; i--, left++, right++)
				*left = *right = (*left >> 1) + (*right >> 1);
		}

		frame->header.mode = MAD_MODE_SINGLE_CHANNEL;
	}

	SYNTH_FRAME(&dechandle->synth, frame);
}

/* the state is copied for gcc to keep it in registers */
static void DitherBlock(WORD *out, mad_fixed_t const *in, ULONG count, struct audio_dither *state)
{
	struct audio_dither dither = *state;

	while (count--)
		*out++ = audio_linear_dither(16, *in++, &dither);

	*state = dither;
}

/* Both channels, or the one they were mixed into: pcm[1] may then be NULL. */
static LONG OutputPCM(DecHandle *dechandle, WORD *pcm[MPEGA_MAX_CHANNELS], LONG quality)
{
	LONG nsamples = 0;
	int ch;

	for (ch = 0; ch < dechandle->synth.pcm.channels; ch++)
	{
		mad_fixed_t const *in = dechandle->synth.pcm.samples[ch];
		WORD *out = pcm[ch];
		LONG i;

		nsamples = dechandle->synth.pcm.length;

		if (dechandle->resample[ch].ratio != MAD_F_ONE)
		{
			nsamples = RESAMPLE_BLOCK(&dechandle->resample[ch], nsamples, in, dechandle->resampled);
			in = dechandle->resampled;
		}

		if (quality < 2)
			for (i = nsamples; i; i--) *out++ = audio_linear_round(16, *in++);
		else
			DitherBlock(out, in, nsamples, &dechandle->dither[ch]);
	}

	return nsamples;
}

MPEGA_STREAM * WRAP_MPEGA_open(char *stream_name, MPEGA_CTRL *ctrl, APTR a4base)
{
	DecHandle *dechandle;

	if (!ctrl || !(dechandle = calloc(1, sizeof(DecHandle)))) return NULL;

	dechandle->pub.handle = dechandle;
	dechandle->ctrl = *ctrl;
	ctrl = &dechandle->ctrl;
	ValidateCtrl(ctrl);

	if (ctrl->bs_access)
	{
		MPEGA_ACCESS *access = &dechandle->access;

		access->func = MPEGA_BSFUNC_OPEN;
		access->data.open.stream_name = stream_name;
		access->data.open.buffer_size = ctrl->stream_buffer_size;
		access->data.open.stream_size = 0;

		dechandle->fh = CALLHOOK(ctrl->bs_access, NULL, access, a4base);

		/* a hook may say -1 for unknown */
		if (access->data.open.stream_size > 0) dechandle->streamsize = access->data.open.stream_size;
		if (access->data.open.buffer_size > 0) ctrl->stream_buffer_size = access->data.open.buffer_size;
		if (ctrl->stream_buffer_size < DEFAULT_BUFFER_SIZE) ctrl->stream_buffer_size = DEFAULT_BUFFER_SIZE;
	}
	else if (stream_name) dechandle->fh = Open(stream_name, MODE_OLDFILE);

	if (dechandle->fh && (dechandle->buffer = malloc(ctrl->stream_buffer_size + MAD_BUFFER_GUARD)))
	{
		if (!ctrl->bs_access)
		{
			/* the buffer is empty and longword-aligned */
			struct FileInfoBlock *fib = (struct FileInfoBlock *)dechandle->buffer;

			if (ExamineFH(dechandle->fh, fib)) dechandle->streamsize = fib->fib_Size;
		}

		if (InitDecoder(&dechandle->pub, ctrl, a4base)) return &dechandle->pub;
	}

	WRAP_MPEGA_close(&dechandle->pub, a4base);
	return NULL;
}

/* Also for a stream that did not open: what the open did not reach is 0. */
void WRAP_MPEGA_close(MPEGA_STREAM *mpega_stream, APTR a4base)
{
	if (mpega_stream)
	{
		DecHandle *dechandle = (DecHandle *) mpega_stream->handle;

		mad_frame_finish(&dechandle->frame);
		mad_stream_finish(&dechandle->stream);

		if (dechandle->fh)
		{
			if (dechandle->ctrl.bs_access)
			{
				dechandle->access.func = MPEGA_BSFUNC_CLOSE;
				CALLHOOK(dechandle->ctrl.bs_access, (APTR)dechandle->fh, &dechandle->access, a4base);
			}
			else Close(dechandle->fh);
		}

		free(dechandle->buffer);
		free(dechandle);
	}
}

/*
 * The next frame, or libmad's error. Behind a frame libmad wants the next one at
 * once, anything else is LOSTSYNC. It can be
 *
 * - a tag, as in two files joined into one: skipped;
 * - bytes without a sync word: BUFLEN, to read on. Of a full buffer only the last
 *   byte is kept, it may be half a sync word;
 * - damage, with a sync word further on: LOSTSYNC.
 */
static LONG NextFrame(DecHandle *dechandle)
{
	struct mad_stream *stream = &dechandle->stream;

	while (mad_frame_decode(&dechandle->frame, stream) == -1)
	{
		UBYTE *p = (UBYTE *)stream->this_frame;
		LONG left = stream->bufend - p;
		ULONG tag;

		if (stream->error != MAD_ERROR_LOSTSYNC || dechandle->eof_flushed) return stream->error;

		tag = (left >= 10) ? CheckID3(p) : 0;
		if (!tag && left >= 3 && p[0] == 'T' && p[1] == 'A' && p[2] == 'G') tag = 128;

		if (!tag)
		{
			for (p = (UBYTE *)stream->next_frame; p + 1 < stream->bufend; p++)
				if (p[0] == 0xFF && (p[1] & 0xE0) == 0xE0) return MAD_ERROR_LOSTSYNC;

			/* may be a tag cut short, CheckID3() needs 10 bytes */
			if (left < 10) stream->next_frame = stream->this_frame;
			else if (left >= dechandle->ctrl.stream_buffer_size) stream->next_frame = stream->bufend - 1;

			return MAD_ERROR_BUFLEN;
		}

		mad_stream_skip(stream, tag);
	}

	return 0;
}

/* Reads on behind the unused rest. Returns 0, or the MPEGA_ERR_* that ends the call. */
static LONG Refill(DecHandle *dechandle, APTR a4base)
{
	struct mad_stream *stream = &dechandle->stream;
	LONG bufsize = dechandle->ctrl.stream_buffer_size, search = dechandle->post_seek, got;
	/* after a short read the buffer is not full */
	LONG len = stream->bufend - stream->next_frame;

	if (len >= bufsize)
	{
		/* a frame larger than the buffer: drop it and search on */
		len = 0;
		search = 1;
	}

	bcopy(stream->next_frame, dechandle->buffer, len);
	got = ReadFunc(dechandle, dechandle->buffer + len, bufsize - len, a4base);

	/* no frame yet: as much as the open reads */
	if (got > 0 && dechandle->post_seek) got = TopUp(dechandle, len + got, a4base) - len;

	if (got == 0)
	{
		/* The end. The last frame is still here, but libmad wants guard bytes
		   behind it, so this once they count as data. */
		if (!len || dechandle->eof_flushed) return MPEGA_ERR_EOF;

		dechandle->eof_flushed = 1;
	}

	/* after a failed read too, the rest has moved */
	if (got > 0) len += got;
	bzero(dechandle->buffer + len, MAD_BUFFER_GUARD);
	mad_stream_buffer(stream, dechandle->buffer, got ? len : len + MAD_BUFFER_GUARD);

	/* mad_stream_buffer() sets sync. Search instead, with the next header as
	   proof; the last frame has none. */
	if (got > 0 && search) stream->sync = 0;

	return (got < 0) ? MPEGA_ERR_BADVALUE : 0;
}

LONG WRAP_MPEGA_decode_frame(MPEGA_STREAM *mpega_stream, WORD *pcm[MPEGA_MAX_CHANNELS], APTR a4base)
{
	if (mpega_stream && pcm && pcm[0])
	{
		DecHandle *dechandle = (DecHandle *) mpega_stream->handle;
		LONG error, tries = 32;	/* errors skipped in one call */

		while ((error = NextFrame(dechandle)) != 0)
		{
			/* Short reads need several. It ends: each brings a byte, drops a full
			   buffer or meets the end. */
			if (error == MAD_ERROR_BUFLEN)
			{
				if ((error = Refill(dechandle, a4base)) != 0) return error;
			}

			/* until the first frame, see post_seek */
			else if (!dechandle->post_seek || !MAD_RECOVERABLE(error) || !tries--) break;
		}

		if (error)
		{
			/* only the guard bytes are left */
			if (dechandle->eof_flushed) return MPEGA_ERR_EOF;

			/* a damaged header: search as after a seek */
			if (!dechandle->stream.sync)
			{
				dechandle->stream.md_len = 0;
				dechandle->post_seek = 1;
			}

			switch (error)
			{
				case MAD_ERROR_NOMEM:
					return MPEGA_ERR_MEM;

				case MAD_ERROR_LOSTSYNC:
					return MPEGA_ERR_NO_SYNC;

				case MAD_ERROR_BADBIGVALUES:
				case MAD_ERROR_BADBLOCKTYPE:
				case MAD_ERROR_BADSCFSI:
				case MAD_ERROR_BADHUFFDATA:
					/* low quality and forced Hi-Fi play on */
#ifndef MPEGA_FORCE_HIFI
					if (mpega_stream->dec_quality > 0) return MPEGA_ERR_BADFRAME;
#endif
					break;

				default:
					return MPEGA_ERR_BADFRAME;
			}
		}

		dechandle->post_seek = 0;

		mad_timer_add(&dechandle->timer, dechandle->frame.header.duration);

		SetStreamValues(mpega_stream, &dechandle->frame.header);
		SetStreamOptions(mpega_stream, &dechandle->ctrl, dechandle);

		Synthesize(dechandle);

		/* No right-hand buffer: mixed after the synthesis, whose filter needs both
		   channels when the buffer comes back. */
		if (!pcm[1] && dechandle->synth.pcm.channels == 2)
		{
			mad_fixed_t *left = dechandle->synth.pcm.samples[0], *right = dechandle->synth.pcm.samples[1];
			int i;

			for (i = dechandle->synth.pcm.length; i; i--, left++, right++) *left = (*left >> 1) + (*right >> 1);
			dechandle->synth.pcm.channels = 1;
		}

		/* after the synthesis, which has little headroom with FPM_DEFAULT */
		if (dechandle->gain != MAD_F_ONE)
		{
			unsigned int ch, i;

#if defined(FPM_DEFAULT)
			/* The exact product from four 16x16 ones, as the 68060 has no 64-bit MULS.L.
			   A negative sample adds 2^28 - 1 first, to round down like >>. */
			unsigned short gh = (unsigned int)dechandle->gain >> 16, gl = dechandle->gain;

			for (ch = 0; ch < dechandle->synth.pcm.channels; ch++)
				for (i = 0; i < dechandle->synth.pcm.length; i++)
				{
					unsigned int m = (unsigned int)(dechandle->synth.pcm.samples[ch][i] >> 31);
					unsigned int a = ((unsigned int)dechandle->synth.pcm.samples[ch][i] ^ m) - m;
					unsigned short ah = a >> 16, al = a;
					unsigned int hh = (unsigned int)ah * gh;
					unsigned int mid = (unsigned int)ah * gl + (unsigned int)al * gh
							 + (((unsigned int)al * gl + (m & 0xffff)) >> 16) + (m & 0xfff);
					unsigned int v = (hh < (1 << 24)) ? (hh << 4) + (mid >> 12) : MAD_F_ONE;

					if (v > MAD_F_ONE) v = MAD_F_ONE;
					dechandle->synth.pcm.samples[ch][i] = (mad_fixed_t)((v ^ m) - m);
				}
#else
			if (mpega_dsp060)
			{
				signed short gh = dechandle->gain >> 16, gl = (dechandle->gain & 0xffff) >> 1;

				for (ch = 0; ch < dechandle->synth.pcm.channels; ch++)
					for (i = 0; i < dechandle->synth.pcm.length; i++)
						dechandle->synth.pcm.samples[ch][i] = mad_f_gain(dechandle->synth.pcm.samples[ch][i], gh, gl);
			} else {
				for (ch = 0; ch < dechandle->synth.pcm.channels; ch++)
					for (i = 0; i < dechandle->synth.pcm.length; i++)
					{
						long long v = ((long long)dechandle->synth.pcm.samples[ch][i] * dechandle->gain) >> MAD_F_FRACBITS;

						dechandle->synth.pcm.samples[ch][i] = (v > MAD_F_ONE) ? MAD_F_ONE : (v < -MAD_F_ONE) ? -MAD_F_ONE : (mad_fixed_t)v;
					}
			}
#endif
		}

		return OutputPCM(dechandle, pcm, mpega_stream->dec_quality);
	}

	return MPEGA_ERR_BADVALUE;
}

LONG WRAP_MPEGA_seek(MPEGA_STREAM *mpega_stream, ULONG ms_time_position, APTR a4base)
{
	if (mpega_stream)
	{
		DecHandle *dechandle = (DecHandle *) mpega_stream->handle;
		MPEGA_CTRL *ctrl = &dechandle->ctrl;
		LONG pos, error;

		ULONG upos, achieved_ms = ms_time_position, kbps = 0;
		int toc = (dechandle->tag.flags & TAG_VBR) && (dechandle->tag.xing.flags & TAG_XING_TOC);

		if (toc)
		{
			/* entry[i] is where percent i begins, in 1/256 of the file. The rest of
			   the way to the next one is interpolated. */
			UBYTE const *entry = dechandle->tag.xing.toc;
			ULONG step, part, i, at;

			step = (dechandle->tag.xing.flags & TAG_XING_BYTES)
				 ? (dechandle->tag.xing.bytes / 256)
				 : (AudioBytes(dechandle) / 256);

			if (achieved_ms > mpega_stream->ms_duration) achieved_ms = mpega_stream->ms_duration;

			part = mpega_stream->ms_duration / 100 + 1;	/* + 1: never 0, and i stays below 100 */
			i = achieved_ms / part;
			at = entry[i] * 256 + ((i < 99 ? entry[i + 1] : 256) - entry[i]) * (achieved_ms % part * 256 / part);

			upos = step * (at >> 8) + step * (at & 255) / 256 + dechandle->streamskip;
		} else {
			/* split, bytes per second * ms would overflow */
			ULONG bps;

			kbps = dechandle->open_kbps ? dechandle->open_kbps : mpega_stream->bitrate;
			bps = kbps * 125UL;

			upos = bps * (ms_time_position / 1000UL)
			     + (bps * (ms_time_position % 1000UL)) / 1000UL
			     + dechandle->streamskip;
		}

		/* Seek() fails behind the end of a file. The guess is no limit. */
		if (upos < dechandle->streamskip) upos = dechandle->streamskip;
		if (dechandle->size_known && dechandle->streamsize > dechandle->streamskip && upos > dechandle->streamsize)
			upos = dechandle->streamsize;

		/* the time reached, not the one asked for */
		if (!toc) achieved_ms = AudioMs(upos - dechandle->streamskip, kbps);

		pos = (LONG)upos;

		if (ctrl->bs_access == NULL)
		{
			/* V36/V37 may not return -1 on an error, see dos.doc */
			SetIoErr(0);
			error = (Seek(dechandle->fh, pos, OFFSET_BEGINNING) == -1 || IoErr()) ? -1 : 0;
		} else {
			MPEGA_ACCESS *access = &dechandle->access;

			access->func = MPEGA_BSFUNC_SEEK;
			access->data.seek.abs_byte_seek_pos = pos;

			error = CALLHOOK(ctrl->bs_access, (APTR)dechandle->fh, access, a4base);
		}

		if (error == 0)
		{
			LONG bytes;

			bytes = ReadFunc(dechandle, dechandle->buffer, ctrl->stream_buffer_size, a4base);

			/* after a failed read too: the next decode reads on from here */
			error = (bytes == 0) ? MPEGA_ERR_EOF : (bytes < 0) ? MPEGA_ERR_BADVALUE : 0;
			bytes = error ? 0 : TopUp(dechandle, bytes, a4base);

			bzero(dechandle->buffer + bytes, MAD_BUFFER_GUARD);
			mad_stream_buffer(&dechandle->stream, dechandle->buffer, bytes);

			/* the bit reservoir and a tag to skip belong to the old position */
			dechandle->stream.md_len = 0;

			dechandle->stream.skiplen = 0;

			dechandle->eof_flushed = 0;

			dechandle->post_seek = 1;

			mad_frame_mute(&dechandle->frame);
			mad_synth_mute(&dechandle->synth);
			dechandle->stream.sync = 0;

			/* If we seek somewhere other than the beginning we need to flush out junk audio */
			if (pos > dechandle->streamskip)
			{
				/* false sync words; bounded, garbage must not spin here */
				int tries = 32;

				while (tries-- && mad_frame_decode(&dechandle->frame, &dechandle->stream) == -1)
					if (!MAD_RECOVERABLE(dechandle->stream.error)) break;

				mad_frame_decode(&dechandle->frame, &dechandle->stream);
				Synthesize(dechandle);
			}

			mad_timer_set(&dechandle->timer, 0, achieved_ms, 1000);

			return error;
		}
	}

	return MPEGA_ERR_BADVALUE;
}

LONG WRAP_MPEGA_time(MPEGA_STREAM *mpega_stream, ULONG *ms_time_position)
{
	if (mpega_stream && ms_time_position)
	{
		DecHandle *dechandle = (DecHandle *) mpega_stream->handle;

		*ms_time_position = mad_timer_count(dechandle->timer, MAD_UNITS_MILLISECONDS);
		return 0;
	}

	return MPEGA_ERR_BADVALUE;
}

LONG WRAP_MPEGA_find_sync(UBYTE *buffer, LONG buffer_size)
{
	LONG i;

	if (!buffer || buffer_size <= 75) return MPEGA_ERR_BADVALUE;

	for (i = 0; i < buffer_size - 1; i++)
		if (buffer[i] == 0xFF && (buffer[i+1] & 0xE0) == 0xE0) return i;

	return MPEGA_ERR_NO_SYNC;
}

LONG WRAP_MPEGA_scale(MPEGA_STREAM *mpega_stream, LONG scale_percent)
{
	if (mpega_stream)
	{
		DecHandle *dechandle = (DecHandle *) mpega_stream->handle;
		long long scaled;	/* 64-bit avoids signed overflow */

		if (scale_percent < 0) scale_percent = 0;
		if (scale_percent > 800) scale_percent = 800;

		/* 100 % has to be exactly MAD_F_ONE, or the gain loop runs */
		scaled = (long long)dechandle->replaygain * scale_percent / 100;
		dechandle->gain = (scaled > MAD_F_MAX) ? MAD_F_MAX : scaled;

		return 0;
	}

	return MPEGA_ERR_BADVALUE;
}
