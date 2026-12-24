/* For the tests on the host: LONG has 32 bits as on the Amiga, pointers have 64. */

#ifndef EXEC_TYPES_H
#define EXEC_TYPES_H

#include <stddef.h>
#include <stdint.h>

typedef unsigned char      UBYTE;
typedef signed short       WORD;
typedef unsigned short     UWORD;
typedef signed int         LONG;   /* 32 bit, as on m68k */
typedef unsigned int       ULONG;  /* 32 bit, as on m68k */

typedef char               TEXT;
typedef void              *APTR;
typedef short              BOOL;

typedef uintptr_t          IPTR;   /* AROS integer-sized pointer */

/* 32 bits as on the Amiga, see amiga_shim.c */
typedef ULONG              BPTR;

#ifndef TRUE
#define TRUE  1
#endif
#ifndef FALSE
#define FALSE 0
#endif
#ifndef NULL
#define NULL ((void *)0)
#endif

#endif /* EXEC_TYPES_H */
