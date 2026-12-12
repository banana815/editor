#ifndef CE_PUBLISH_INTERNAL_H
#define CE_PUBLISH_INTERNAL_H
#include "document_publish.h"
#include <stdlib.h>
#include <string.h>

#define LIMIT ((size_t)16*1024*1024)
typedef struct {
    char *data;
    size_t size, capacity, limit; /* zero limit selects the article limit */
    bool failed, xhtml, table_cell;
    size_t *remaining; /* Optional shared byte budget for a multipart publication. */
} PublishBuffer;

static inline bool putn(PublishBuffer *b,const char *s,size_t n) {
    size_t limit=b->limit?b->limit:LIMIT;
    if(b->failed || n>limit-b->size || (b->remaining && n>*b->remaining)) { b->failed=true; return false; }
    size_t needed=b->size+n+1;
    if(needed>b->capacity) {
        size_t cap=b->capacity?b->capacity:128;
        while(cap<needed) cap=cap>limit/2?limit+1:cap*2;
        char *next=realloc(b->data,cap);
        if(!next) { b->failed=true; return false; }
        b->data=next; b->capacity=cap;
    }
    memcpy(b->data+b->size,s,n); b->size+=n; b->data[b->size]=0;
    if(b->remaining) *b->remaining-=n;
    return true;
}
static inline bool puts_b(PublishBuffer *b,const char *s) { return putn(b,s,strlen(s)); }
/* XML element/attribute values retain literal newlines. */
static inline bool xml_escape(PublishBuffer *b,const char *s) {
    while(*s && !b->failed) {
        size_t n=strcspn(s,"&<>\"");
        putn(b,s,n); s+=n;
        if(*s) {
            puts_b(b,*s=='&'?"&amp;":*s=='<'?"&lt;":*s=='>'?"&gt;":"&quot;");
            s++;
        }
    }
    return !b->failed;
}
typedef bool (*CePublishHeading)(void *context,int level,const char *id,const char *label);
char *ce_document_publish_xhtml(const CeDocument *doc,CePublishAtomHtml atom,void *atom_context,
                                CePublishImageUrl image,void *image_context,CePublishHeading heading,
                                void *heading_context,char *error,size_t capacity);
#endif
