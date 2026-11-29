#ifndef CE_TEST_FAULT_ALLOC_H
#define CE_TEST_FAULT_ALLOC_H

#include "cJSON.h"
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Fail every allocation from the selected call onward, including cleanup
 * attempts. Keep realloc's original block live when growth fails. */
typedef union {
    long double alignment;
    void *pointer;
    unsigned char padding[32];
    size_t size;
} FaultAllocation;
static size_t fault_calls, fault_at, fault_rejected, fault_live, fault_bytes, fault_reallocs;
static inline bool reject_allocation(void) {
    ++fault_calls;
    if (fault_at && fault_calls >= fault_at) { ++fault_rejected; return true; }
    return false;
}
static inline void *fault_malloc(size_t size) {
    if (reject_allocation() || size > SIZE_MAX - sizeof(FaultAllocation)) return NULL;
    FaultAllocation *p = malloc(sizeof *p + size);
    if (!p) return NULL;
    p->size = size; ++fault_live; fault_bytes += size; return p + 1;
}
static inline void fault_free(void *memory) {
    if (!memory) return;
    FaultAllocation *p = (FaultAllocation *)memory - 1;
    assert(fault_live && fault_bytes >= p->size);
    --fault_live; fault_bytes -= p->size; free(p);
}
static inline void *fault_calloc(size_t count, size_t size) {
    if (count && size > SIZE_MAX / count) return NULL;
    void *p = fault_malloc(count * size); if (p) memset(p, 0, count * size); return p;
}
static inline void *fault_realloc(void *memory, size_t size) {
    ++fault_reallocs;
    if (!memory) return fault_malloc(size);
    if (!size) { fault_free(memory); return NULL; }
    if (reject_allocation() || size > SIZE_MAX - sizeof(FaultAllocation)) return NULL;
    FaultAllocation *old = (FaultAllocation *)memory - 1;
    size_t before = old->size;
    FaultAllocation *p = realloc(old, sizeof *old + size); if (!p) return NULL;
    p->size = size; fault_bytes = fault_bytes - before + size; return p + 1;
}

static inline void fault_begin(size_t point) {
    fault_calls = fault_rejected = fault_reallocs = 0;
    fault_at = point;
}
static inline size_t fault_end(void) {
    assert(!fault_at || fault_rejected);
    fault_at = 0;
    return fault_calls;
}
static inline void fault_install_json_hooks(void) {
    cJSON_Hooks hooks = {fault_malloc, fault_free};
    cJSON_InitHooks(&hooks);
}

#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#include <stdio.h>

/* Count the linked implementation and its dependencies, including ordinary
 * malloc/realloc calls outside cJSON. Deny one call, then allow cleanup. */
static size_t crt_calls,crt_deny;
static _CRT_ALLOC_HOOK crt_previous;
static int __cdecl crt_allocation(int op,void *data,size_t size,int block,long request,const unsigned char *file,int line) {
    (void)data; (void)size; (void)request; (void)file; (void)line;
    if(block==_NORMAL_BLOCK && (op==_HOOK_ALLOC || op==_HOOK_REALLOC)) return ++crt_calls!=crt_deny;
    return 1;
}
static inline void crt_fault_begin(size_t point) {
    crt_calls=0; crt_deny=point;
    crt_previous=_CrtSetAllocHook(crt_allocation);
}
static inline size_t crt_fault_end(void) {
    _CrtSetAllocHook(crt_previous);
    return crt_calls;
}
static inline void crt_check_released(const _CrtMemState *before,const char *operation,size_t point) {
    _CrtMemState after,delta;
    _CrtMemCheckpoint(&after);
    if(_CrtMemDifference(&delta,before,&after)) {
        fprintf(stderr,"%s leaked at CRT allocation %zu\n",operation,point);
        _CrtMemDumpAllObjectsSince(before);
        assert(0);
    }
}
#endif
#endif
