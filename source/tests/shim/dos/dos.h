/* For the tests on the host, laid out as in the NDK. */

#ifndef DOS_DOS_H
#define DOS_DOS_H

#include <exec/types.h>

#define MODE_OLDFILE      1005

#define OFFSET_BEGINNING  (-1)
#define OFFSET_CURRENT    0
#define OFFSET_END        1

struct DateStamp {
    LONG ds_Days;
    LONG ds_Minute;
    LONG ds_Tick;
};

struct FileInfoBlock {
    LONG   fib_DiskKey;
    LONG   fib_DirEntryType;
    TEXT   fib_FileName[108];
    LONG   fib_Protection;
    LONG   fib_EntryType;
    LONG   fib_Size;            /* number of bytes in file */
    LONG   fib_NumBlocks;
    struct DateStamp fib_Date;
    TEXT   fib_Comment[80];
    UWORD  fib_OwnerUID;
    UWORD  fib_OwnerGID;
    UBYTE  fib_Reserved[32];
};

#endif /* DOS_DOS_H */
