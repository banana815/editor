#ifndef CE_ARTICLE_PICKER_H
#define CE_ARTICLE_PICKER_H

#include "note_store.h"
#include <string.h>

/* Preserve names such as ".md" and "  .txt" which have no visible stem. */
static inline size_t article_picker_title_length(const char *filename) {
    const char *dot=strrchr(filename,'.');
    if(dot && strspn(filename," ")<(size_t)(dot-filename)) return (size_t)(dot-filename);
    return strlen(filename);
}

static inline unsigned char article_picker_fold(unsigned char c) {
    return c>='A' && c<='Z'?(unsigned char)(c+('a'-'A')):c;
}

/* NoteStore filenames are limited to 255 UTF-8 bytes. Compile the ASCII fold
 * and prefix table once so even repeated-prefix queries scan titles linearly. */
typedef struct {
    unsigned char bytes[255],prefix[255];
    size_t length;
} ArticlePickerQuery;

static inline unsigned article_picker_rank(const char *name,const ArticlePickerQuery *query) {
    size_t length=article_picker_title_length(name),matched=0;
    if(query->length>length) return 3;
    for(size_t i=0;i<length;i++) {
        unsigned char c=article_picker_fold((unsigned char)name[i]);
        while(matched && query->bytes[matched]!=c) matched=query->prefix[matched-1];
        if(query->bytes[matched]==c) ++matched;
        if(matched==query->length) {
            if(length==matched) return 0;
            return i+1==matched?1:2;
        }
    }
    return 3;
}

/* Return the total independent of output capacity. All indices refer to
 * the original NoteList. With no query, offer the previous note first and
 * the current note last. A nonempty query is ranked solely by title. */
static inline size_t article_picker_match(const NoteList *files,const char *query,
    const char *active,const char *previous,size_t *indices,size_t capacity) {
    if(!files || !files->names || !files->count) return 0;
    if(!indices) capacity=0;
    if(capacity>files->count) capacity=files->count;

    if(!query || !*query) {
        size_t count=0,first=files->count,last=files->count;
        if(capacity && previous && (!active || strcmp(previous,active))) {
            for(size_t i=0;i<files->count;i++) if(!strcmp(files->names[i],previous)) {
                first=i; indices[count++]=i; break;
            }
        }
        for(size_t i=0;i<files->count && count<capacity;i++) {
            if(active && !strcmp(files->names[i],active)) last=i;
            else if(i!=first) indices[count++]=i;
        }
        if(last<files->count && count<capacity) indices[count]=last;
        return files->count;
    }

    ArticlePickerQuery term;
    for(term.length=0;query[term.length];term.length++) {
        if(term.length==sizeof term.bytes) return 0;
        unsigned char c=article_picker_fold((unsigned char)query[term.length]);
        size_t prefix=term.length?term.prefix[term.length-1]:0;
        while(prefix && term.bytes[prefix]!=c) prefix=term.prefix[prefix-1];
        if(term.length && term.bytes[prefix]==c) ++prefix;
        term.bytes[term.length]=c;
        term.prefix[term.length]=(unsigned char)prefix;
    }

    size_t counts[3]={0},first=files->count;
    for(size_t i=0;i<files->count;i++) {
        unsigned rank=article_picker_rank(files->names[i],&term);
        if(rank<3) {
            ++counts[rank];
            if(first==files->count) first=i;
        }
    }
    size_t total=counts[0]+counts[1]+counts[2];
    if(capacity>total) capacity=total;
    /* Place each result directly in its rank's range. The second scan stops
     * as soon as the caller's visible rows are filled. */
    size_t next[3]={0,counts[0],counts[0]+counts[1]},filled=0;
    for(size_t i=first;i<files->count && filled<capacity;i++) {
        unsigned rank=article_picker_rank(files->names[i],&term);
        if(rank<3 && next[rank]<capacity) {
            indices[next[rank]++]=i;
            ++filled;
        }
    }
    return total;
}
#endif
