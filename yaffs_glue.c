/* -- malloc -- */

#include "util/malloc_tracker.h"

void *yaffsfs_malloc(size_t size)
{
    return mt_malloc(size);
}


void yaffsfs_free(void *ptr)
{
    mt_free(ptr);
}


/* -- errors -- */

#include "stdio.h"
#include "assert.h"

extern int yaffs_abort_bug;

void yaffs_bug_fn(const char *file_name, int line_no)
{
    /* fprintf(stderr, "yaffs bug detected %s:%d\n", */
    /*     file_name, line_no); */

    yaffs_abort_bug = 1;

    /* assert(0); */
}

#include <errno.h>
#include <unistd.h>

/*
 * yaffsfs_SetError() and yaffsfs_GetError()
 * Do whatever to set the system error.
 * yaffsfs_GetError() just fetches the last error.
 */

static int yaffsfs_lastError;

void yaffsfs_SetError(int err)
{
    //Do whatever to set error
    yaffsfs_lastError = err;
    errno = err;
}

int yaffsfs_GetLastError(void)
{
    return yaffsfs_lastError;
}

#include "yaffs_trace.h"
unsigned int yaffs_trace_mask = 0;

/* -- various others -- */

/*
 * yaffsfs_CheckMemRegion()
 * Check that access to an address is valid.
 * This can check memory is in bounds and is writable etc.
 *
 * Returns 0 if ok, negative if not.
 */
int yaffsfs_CheckMemRegion(const void *addr, size_t size, int write_request)
{
    (void) size;
    (void) write_request;

    if(!addr)
        return -1;
    return 0;
}

#include <time.h>
#include <stdint.h>
uint32_t yaffsfs_CurrentTime(void)
{
    return time(NULL);
}


/* -- anything else -- */
/* Just stubs, no implementations */

void yaffsfs_Lock(void)
{
}

void yaffsfs_Unlock(void)
{
}

void yaffsfs_LockInit(void)
{
}
