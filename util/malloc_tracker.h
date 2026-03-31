#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>

void  *mt_malloc(size_t size);
void  *mt_calloc(size_t nmemb, size_t size);
void  *mt_realloc(void *ptr, size_t size);
void   mt_free(void *ptr);

size_t mt_current_bytes(void);
size_t mt_peak_bytes(void);

#ifdef MALLOC_TRACKER_IMPLEMENTATION

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

typedef struct MtHeader {
    size_t size;
} MtHeader;

static size_t mt_current = 0;
static size_t mt_peak = 0;
static int mt_do_debug = 0;

static void mt_inc_bytes(size_t sz)
{
    mt_current += sz;
    if (mt_current > mt_peak) {
        mt_peak = mt_current;
    }
}

static void mt_dec_bytes(size_t sz)
{
    if (sz > mt_current) {
        mt_current = 0;
    } else {
        mt_current -= sz;
    }
}

void *mt_malloc(size_t size)
{
    if (mt_do_debug)
        printf("malloc: size %zu\n", size);
    if (size > 4096) {
		/* printf("large malloc: size %zu\n", size); */
    }

    MtHeader *h = (MtHeader *)malloc(sizeof(MtHeader) + size);
    if (!h) return NULL;

    h->size = size;
    mt_inc_bytes(size);

    return (void *)(h + 1);
}

void *mt_calloc(size_t nmemb, size_t size)
{
    if (mt_do_debug)
        printf("calloc: nmemb %zu size %zu\n", nmemb, size);

    if (nmemb && size > (size_t)-1 / nmemb) {
        return NULL;
    }

    size_t total = nmemb * size;
    if (total == 0) total = 1;

    MtHeader *h = (MtHeader *)malloc(sizeof(MtHeader) + total);
    if (!h) return NULL;

    h->size = total;
    mt_inc_bytes(total);

    void *user_ptr = (void *)(h + 1);
    memset(user_ptr, 0, total);
    return user_ptr;
}

void *mt_realloc(void *ptr, size_t size)
{
    if (mt_do_debug)
        printf("realloc: size %zu\n", size);

    if (ptr == NULL) {
        return mt_malloc(size);
    }

    if (size == 0) {
        mt_free(ptr);
        return NULL;
    }

    MtHeader *old_h = (MtHeader *)ptr - 1;
    size_t old_size = old_h->size;

    MtHeader *new_h = (MtHeader *)realloc(old_h, sizeof(MtHeader) + size);
    if (!new_h) {
        return NULL;
    }

    new_h->size = size;

    if (size > old_size) {
        mt_inc_bytes(size - old_size);
    } else if (size < old_size) {
        mt_dec_bytes(old_size - size);
    }

    return (void *)(new_h + 1);
}

void mt_free(void *ptr)
{
    if (mt_do_debug)
        printf("free: ptr %p\n", ptr);

    if (!ptr) return;

    MtHeader *h = (MtHeader *)ptr - 1;
    size_t sz = h->size;

    mt_dec_bytes(sz);
    free(h);
}

size_t mt_current_bytes(void)
{
    return mt_current;
}

size_t mt_peak_bytes(void)
{
    return mt_peak;
}

#endif /* MALLOC_TRACKER_IMPLEMENTATION */

#ifdef __cplusplus
}
#endif
