/* For the tests on the host: CALLHOOK as a plain call. */

#ifndef AROS_ASMCALL_H
#define AROS_ASMCALL_H

#include <exec/types.h>

#define AROS_UFCA(type, value, reg) ((APTR)(IPTR)(value))

typedef IPTR (*mpega_hookfn_t)(APTR, APTR, APTR, APTR);

#define AROS_UFC4(rettype, fn, a0, a1, a2, a3) \
    ((rettype)((mpega_hookfn_t)(fn))((a0), (a1), (a2), (a3)))

#endif /* AROS_ASMCALL_H */
