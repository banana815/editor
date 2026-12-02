#ifndef CE_PUBLISH_BUFFER_H
#define CE_PUBLISH_BUFFER_H
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define CE_PUBLISH_LIMIT ((size_t)16*1024*1024)
typedef struct { char *data; size_t size, capacity; bool failed; } PublishBuffer;
static inline bool putn(PublishBuffer *b,const char *s,size_t n) {
    if(b->failed || n>CE_PUBLISH_LIMIT-b->size) { b->failed=true; return false; }
    size_t needed=b->size+n+1;
    if(needed>b->capacity) {
        size_t cap=b->capacity?b->capacity:128;
        while(cap<needed) cap=cap>CE_PUBLISH_LIMIT/2?CE_PUBLISH_LIMIT+1:cap*2;
        char *next=realloc(b->data,cap);
        if(!next) { b->failed=true; return false; }
        b->data=next; b->capacity=cap;
    }
    memcpy(b->data+b->size,s,n); b->size+=n; b->data[b->size]=0; return true;
}
static inline bool puts_b(PublishBuffer *b,const char *s) { return putn(b,s,strlen(s)); }
#endif
