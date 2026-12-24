#include <exec/memory.h>
#include <proto/exec.h>

/* The rest comes from libnix. No memory pool: on Kickstart 3.0 and 3.1 it keeps
   its empty puddles. */
void *malloc(unsigned long size)
{
	return AllocVec(size, MEMF_PUBLIC);
}

void *calloc(unsigned long nobj, unsigned long size)
{
	return AllocVec(nobj * size, MEMF_PUBLIC | MEMF_CLEAR);
}

void free(void *ptr)
{
	FreeVec(ptr);
}
