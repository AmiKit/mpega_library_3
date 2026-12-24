#include "library_init.h"

#include <exec/memory.h>
#include <exec/resident.h>
#include <exec/initializers.h>

#include "wrap_mpega.h"

/* Reserved library-function and dummy entrypoint */
LONG LIB_Reserved(void)
{
	return 0;
}

struct ExecBase *SysBase;
struct DosLibrary *DOSBase;

BPTR LIB_Expunge(REG(a6, struct PrivateBase *PrivateBase))
{
	if ((PrivateBase->pv_Lib.lib_OpenCnt == 0))
	{
		BPTR seglist;

		seglist = PrivateBase->pv_SegList;
		Remove(&PrivateBase->pv_Lib.lib_Node);
		CloseLibrary((struct Library *)DOSBase);

		FreeMem((APTR)((ULONG)(PrivateBase) - (ULONG)(PrivateBase->pv_Lib.lib_NegSize)),
				PrivateBase->pv_Lib.lib_NegSize + PrivateBase->pv_Lib.lib_PosSize);

		return seglist;
	} else PrivateBase->pv_Lib.lib_Flags |= LIBF_DELEXP;

	return 0L;
}

struct Library * LibInit(REG(d0, struct PrivateBase *PrivateBase), REG(a0, BPTR SegList), REG(a6, struct ExecBase *sysbase))
{
	SysBase = sysbase;

	/* a 68000 would crash on the first 68020 instruction */
	if (!(sysbase->AttnFlags & AFF_68020))
		goto free_base;

#if defined(FPM_64BIT)
	{
		extern int mpega_dsp060;

		mpega_dsp060 = (sysbase->AttnFlags & AFF_68060) != 0;
	}
#endif

	/* Kickstart 2.04, for StackSwap() */
	if ((DOSBase = (struct DosLibrary *)OpenLibrary("dos.library", 37)))
	{
		PrivateBase->pv_Lib.lib_Revision     = LIB_REVISION;
		PrivateBase->pv_SegList              = SegList;

		return &PrivateBase->pv_Lib;
	}

free_base:
	/* a failed init frees the base itself, see InitResident() in exec.doc */
	FreeMem((APTR)((ULONG)(PrivateBase) - (ULONG)(PrivateBase->pv_Lib.lib_NegSize)),
			PrivateBase->pv_Lib.lib_NegSize + PrivateBase->pv_Lib.lib_PosSize);

	return NULL;
}

struct Library * LIB_Open(REG(a6, struct PrivateBase *PrivateBase))
{
	PrivateBase->pv_Lib.lib_Flags &= ~LIBF_DELEXP;
	PrivateBase->pv_Lib.lib_OpenCnt++;

	return &PrivateBase->pv_Lib;
}

BPTR LIB_Close(REG(a6, struct PrivateBase *PrivateBase))
{
	if (PrivateBase->pv_Lib.lib_OpenCnt > 0) PrivateBase->pv_Lib.lib_OpenCnt--;

	if ((PrivateBase->pv_Lib.lib_OpenCnt == 0) && (PrivateBase->pv_Lib.lib_Flags & LIBF_DELEXP))
		return LIB_Expunge(PrivateBase);

	return 0L;
}

/* TRUE when the caller has less stack left than the decoder needs */
static int StackIsLow(void)
{
	register char *stackptr __asm("sp");

	__asm("":"=r"(stackptr));	/* force gcc to acknowledge usage of the sp register */

	return (stackptr - (char *)FindTask(NULL)->tc_SPLower) < STACK_THRESHOLD;
}

/* Runs func(a, b, c) on the stack in blk. Everything goes through the block:
   locals are addressed through the sp that is swapped away. sw stays in a
   register that StackSwap() preserves. Needs -fno-defer-pop, see the Makefile. */
static __attribute__((noinline)) ULONG SwapCall(char *blk, SwapFunc func, ULONG a, ULONG b, ULONG c)
{
	register struct MyStackSwapStruct *sw __asm("a3") = SWAPSTRUCT(blk);

	sw->Func = func;
	sw->Args[0] = a;
	sw->Args[1] = b;
	sw->Args[2] = c;
	sw->stack.stk_Lower = blk;
	sw->stack.stk_Pointer = sw;
	sw->stack.stk_Upper = (ULONG)sw;

	StackSwap(&sw->stack);
	sw->Return = sw->Func(sw->Args[0], sw->Args[1], sw->Args[2]);
	StackSwap(&sw->stack);

	return sw->Return;
}

MPEGA_STREAM * LIB_MPEGA_open(REG(a6, struct PrivateBase *PrivateBase), REG(a0, char *stream_name), REG(a1, MPEGA_CTRL *ctrl), REG(a4, APTR a4base))
{
	MPEGA_STREAM *mpega_stream;
	char *blk;

	if (!StackIsLow()) return WRAP_MPEGA_open(stream_name, ctrl, a4base);

	if (!(blk = AllocVec(SWAPBLK_SIZE, MEMF_PUBLIC))) return NULL;

	mpega_stream = (MPEGA_STREAM *)SwapCall(blk, (SwapFunc)WRAP_MPEGA_open, (ULONG)stream_name, (ULONG)ctrl, (ULONG)a4base);

	/* for decode_frame and seek; LIB_MPEGA_close frees it */
	SWAPSTRUCT(blk)->InUse = 0;
	if (mpega_stream) WRAP_MPEGA_set_swapblk(mpega_stream, blk);
	else FreeVec(blk);

	return mpega_stream;
}

void LIB_MPEGA_close(REG(a6, struct PrivateBase *PrivateBase), REG(a0, MPEGA_STREAM *mpega_stream), REG(a4, APTR a4base))
{
	/* Read before the close, which frees the handle. A block in use is the
	   stack of another task: better lost than freed. */
	char *blk;

	Forbid();
	blk = WRAP_MPEGA_get_swapblk(mpega_stream);
	if (blk && SWAPSTRUCT(blk)->InUse) blk = NULL;
	Permit();

	WRAP_MPEGA_close(mpega_stream, a4base);

	if (blk) FreeVec(blk);
}

/* decode_frame or seek. With a low stack on the stream's block, or on a new one
   when that is in use; a stream without a block keeps the new one. */
static LONG StreamCall(SwapFunc func, MPEGA_STREAM *mpega_stream, ULONG arg, APTR a4base)
{
	char *own, *blk;
	LONG result;

	if (!StackIsLow()) return func((ULONG)mpega_stream, arg, (ULONG)a4base);

	Forbid();
	blk = own = WRAP_MPEGA_get_swapblk(mpega_stream);
	if (!own || SWAPSTRUCT(own)->InUse)
	{
		blk = AllocVec(SWAPBLK_SIZE, MEMF_PUBLIC);
		if (!own) WRAP_MPEGA_set_swapblk(mpega_stream, blk);
	}
	if (blk) SWAPSTRUCT(blk)->InUse = 1;
	Permit();

	if (!blk) return MPEGA_ERR_MEM;

	result = SwapCall(blk, func, (ULONG)mpega_stream, arg, (ULONG)a4base);

	if (blk == WRAP_MPEGA_get_swapblk(mpega_stream)) SWAPSTRUCT(blk)->InUse = 0;
	else FreeVec(blk);

	return result;
}

LONG LIB_MPEGA_decode_frame(REG(a6, struct PrivateBase *PrivateBase), REG(a0, MPEGA_STREAM *mpega_stream), REG(a1, WORD **pcm), REG(a4, APTR a4base))
{
	return StreamCall((SwapFunc)WRAP_MPEGA_decode_frame, mpega_stream, (ULONG)pcm, a4base);
}

LONG LIB_MPEGA_seek(REG(a6, struct PrivateBase *PrivateBase), REG(a0, MPEGA_STREAM *mpega_stream), REG(d0, ULONG ms_time_position), REG(a4, APTR a4base))
{
	return StreamCall((SwapFunc)WRAP_MPEGA_seek, mpega_stream, ms_time_position, a4base);
}

LONG LIB_MPEGA_time(REG(a6, struct PrivateBase *PrivateBase), REG(a0, MPEGA_STREAM *mpega_stream), REG(a1, ULONG *ms_time_position))
{
	return WRAP_MPEGA_time(mpega_stream, ms_time_position);
}

LONG LIB_MPEGA_find_sync(REG(a6, struct PrivateBase *PrivateBase), REG(a0, UBYTE *buffer), REG(d0, LONG buffer_size))
{
	return WRAP_MPEGA_find_sync(buffer, buffer_size);
}

LONG LIB_MPEGA_scale(REG(a6, struct PrivateBase *PrivateBase), REG(a0, MPEGA_STREAM *mpega_stream), REG(d0, LONG scale_percent))
{
	return WRAP_MPEGA_scale(mpega_stream, scale_percent);
}

ULONG LibVectors[] = {
	(ULONG) &LIB_Open,
	(ULONG) &LIB_Close,
	(ULONG) &LIB_Expunge,
	(ULONG) &LIB_Reserved,

	(ULONG) &LIB_MPEGA_open,
	(ULONG) &LIB_MPEGA_close,
	(ULONG) &LIB_MPEGA_decode_frame,
	(ULONG) &LIB_MPEGA_seek,
	(ULONG) &LIB_MPEGA_time,
	(ULONG) &LIB_MPEGA_find_sync,
	(ULONG) &LIB_MPEGA_scale,
	0xFFFFFFFF
};

struct LibInitStruct
{
	ULONG	LibSize;
	void	*FuncTable;
	void	*DataTable;
	void	(*InitFunc)(void);
};

struct LibInitStruct LibInitStruct = {
	sizeof(struct PrivateBase),
	LibVectors,
	NULL,
	(void (*)(void)) &LibInit
};

static const char LibVersion[] = "$VER: " LIB_ID;

/* used: exec finds it by scanning, nothing refers to it */
static const struct Resident RomTag __attribute__((used, __aligned__(2))) = {
	RTC_MATCHWORD,
	(struct Resident *)&RomTag,
	(APTR)(&RomTag + 1),
	RTF_AUTOINIT,
	LIB_VERSION,
	NT_LIBRARY,
	0,
	LIB_NAME,
	(char *)&LibVersion[6],
	&LibInitStruct
};
