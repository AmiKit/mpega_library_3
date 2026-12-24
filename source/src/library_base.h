#ifndef LIBRARY_BASE_H
#define LIBRARY_BASE_H

#define __USE_SYSBASE
#include <proto/exec.h>
#include <exec/execbase.h>
#include <proto/dos.h>

typedef ULONG (*SwapFunc)(ULONG, ULONG, ULONG);	/* WRAP_MPEGA_open, _decode_frame, _seek */

struct MyStackSwapStruct
{
	struct StackSwapStruct stack;
	SwapFunc Func;
	ULONG Args[3];
	ULONG Return;
	ULONG InUse;	/* a call runs on this block */
};

/*
 * A decode takes about 8 KB, most of it III_decode() in mad/layer3.c. Check that
 * after a change in mad/ or of the compiler: -fstack-usage -fcallgraph-info=su,
 * and 4 bytes per call on top. Not much more than needed, the block has to be in
 * one piece.
 */
#define REQ_STACKSIZE 16384	/* the library's own */
#define STACK_THRESHOLD 12288	/* the caller has less: use it */

/* the stack and above it its MyStackSwapStruct */
#define SWAPBLK_SIZE (REQ_STACKSIZE + sizeof(struct MyStackSwapStruct))
#define SWAPSTRUCT(blk) ((struct MyStackSwapStruct *)((char *)(blk) + REQ_STACKSIZE))

/*
 * The stream keeps its block, so decode_frame and seek allocate nothing.
 * StackSwap() saves the caller's stack in the structure: a second call on the
 * same block (another task, a hook that calls decode_frame) would overwrite it.
 * So InUse is tested and set under Forbid(), and the second call gets a block of
 * its own.
 */

struct PrivateBase {
	struct Library pv_Lib;
	UWORD pv_Pad;

	BPTR pv_SegList;
};

#endif
