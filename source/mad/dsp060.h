/*
 * mpega Hi-Fi fork: the 68060 has no 64-bit MULS.L. The Hi-Fi editions carry a
 * second copy of layer12.c, layer3.c, synth.c and resample.c with 16-bit
 * multiplies (MPEGA_060INT), renamed by this file. LibInit sets mpega_dsp060.
 */

# ifndef LIBMAD_DSP060_H
# define LIBMAD_DSP060_H

#  if defined(MPEGA_060INT)
#   define mad_layer_I      mad_layer_I_060
#   define mad_layer_II     mad_layer_II_060
#   define mad_layer_III    mad_layer_III_060
#   define mad_synth_frame  mad_synth_frame_060
#   define resample_block   resample_block_060
#  else
struct mad_stream;
struct mad_frame;
struct mad_synth;
struct resample_state;

extern int mpega_dsp060;

int mad_layer_I_060(struct mad_stream *, struct mad_frame *);
int mad_layer_II_060(struct mad_stream *, struct mad_frame *);
int mad_layer_III_060(struct mad_stream *, struct mad_frame *);
void mad_synth_frame_060(struct mad_synth *, struct mad_frame const *);
unsigned int resample_block_060(struct resample_state *, unsigned int,
				mad_fixed_t const *, mad_fixed_t *);
#  endif

# endif
