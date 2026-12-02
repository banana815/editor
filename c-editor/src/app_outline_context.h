#ifndef APP_OUTLINE_CONTEXT_H
#define APP_OUTLINE_CONTEXT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    size_t generation,viewport_offset,offset,row,entry;
    uint64_t text_revision;
    float width,scroll;
    bool viewport_valid,rich,lookup_valid,followed;
} OutlineContext;
#endif
