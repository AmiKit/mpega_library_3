#include "library_base.h"
#define REG(reg,arg) arg __asm(#reg)

#define AQuote(string) #string								/* Put quotes around the whole thing */
#define AVersion(major,minor) AQuote(major ## . ## minor)	/* Concatenate the two version-numbers */
#define AmVersion(major,minor) AVersion(major,minor)		/* We need to do it this way to elimate the blank spaces */

#define LIB_NAME	"mpega.library"
#define LIB_VERSION	3
#define LIB_REVISION	2
#define LIB_DATE	"(23.12.26)"

#define CLONE_VERSION	1
#define CLONE_REVISION	7

#ifdef MPEGA_FORCE_HIFI
	#define LIBVARIANT " [Hi-Fi forced]"
#elif defined(OPT_ACCURACY)
	#define LIBVARIANT " [Hi-Fi]"
#else
	#define LIBVARIANT " [Bugfix]"
#endif

/* -DMPEGA_PHASE=N marks a test build with [PN] in $VER */
#ifdef MPEGA_PHASE
	#define APhase_(n) AQuote(n)
	#define APhase(n) APhase_(n)
	#define LIBPHASE " [P" APhase(MPEGA_PHASE) "]"
#else
	#define LIBPHASE
#endif

/* the multiplication used, see mad/fixed.h */
#ifdef FPM_64BIT
	#define LIBFPM " [64bit]"
#else
	#define LIBFPM " [default]"
#endif

#define LIB_ID LIB_NAME " " AmVersion(LIB_VERSION,LIB_REVISION) " " LIB_DATE LIBVARIANT LIBFPM LIBPHASE " mpega.library clone v" AmVersion(CLONE_VERSION,CLONE_REVISION) " by Sigbjørn (CISC) Skjæret, using libmad 0.15.1b + 0.16.x fixes - Hi-Fi 68k fork (2026) by Jan Zahurancik / AmiKit - Copyright (C) 2000-2004 Underbit Technologies, Inc."
