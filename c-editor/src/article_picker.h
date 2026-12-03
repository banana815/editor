#ifndef CE_ARTICLE_PICKER_H
#define CE_ARTICLE_PICKER_H

#include "note_store.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* Preserve names such as ".md" and "  .txt" which have no visible stem. */
static inline size_t article_picker_title_length(const char *filename) {
    const char *dot=strrchr(filename,'.');
    if(dot && strspn(filename," ")<(size_t)(dot-filename)) return (size_t)(dot-filename);
    return strlen(filename);
}

static inline unsigned char title_match_fold(unsigned char c) {
    return c>='A' && c<='Z'?(unsigned char)(c+('a'-'A')):c;
}

/* Queries fit the 255-byte picker input. The manuscript titles they search
 * may be longer. Fold and compile the prefix tables once per query. */
typedef struct {
    unsigned char bytes[255],prefix[255],word_prefix[255];
    size_t length;
    struct { unsigned char start,length; } words[128]; /* At most 128 space-separated terms in 255 bytes. */
    size_t word_count;
} TitleMatchQuery;

static inline void title_match_prefix(const unsigned char *bytes,size_t n,unsigned char *table) {
    size_t matched=0;
    table[0]=0;
    for(size_t i=1;i<n;i++) {
        while(matched && bytes[matched]!=bytes[i]) matched=table[matched-1];
        if(bytes[matched]==bytes[i]) ++matched;
        table[i]=(unsigned char)matched;
    }
}

/* Return the byte after the first match, or SIZE_MAX. */
static inline size_t title_match_find(const char *name,size_t start,size_t end,
    const unsigned char *bytes,const unsigned char *prefix,size_t n) {
    size_t matched=0;
    for(size_t i=start;i<end;i++) {
        unsigned char c=title_match_fold((unsigned char)name[i]);
        while(matched && bytes[matched]!=c) matched=prefix[matched-1];
        if(bytes[matched]==c && ++matched==n) return i+1;
    }
    return SIZE_MAX;
}

enum { PICKER_EXACT,PICKER_PREFIX,PICKER_SUBSTRING,PICKER_WORDS,PICKER_NO_MATCH };

/* A missing query is empty. Oversized input preserves the previous table. */
static inline bool title_match_prepare(TitleMatchQuery *out,const char *text) {
    if(!out) return false;
    size_t length=0;
    if(text) while(text[length]) {
        if(length==sizeof out->bytes) return false;
        ++length;
    }
    out->length=length; out->word_count=0;
    if(!length) return true;
    for(size_t i=0;i<length;i++) out->bytes[i]=title_match_fold((unsigned char)text[i]);
    title_match_prefix(out->bytes,length,out->prefix);
    for(size_t start=0;start<length;) {
        if(out->bytes[start]==' ') { ++start; continue; }
        size_t end=start+1;
        while(end<length && out->bytes[end]!=' ') ++end;
        if(start || end<length) title_match_prefix(out->bytes+start,end-start,out->word_prefix+start);
        out->words[out->word_count].start=(unsigned char)start;
        out->words[out->word_count].length=(unsigned char)(end-start);
        ++out->word_count;
        start=end;
    }
    return true;
}

/* Rank a UTF-8 byte span, including punctuation, without reading past length.
 * Empty queries have no rank; each picker supplies its own default ordering. */
static inline unsigned title_match_rank(const char *name,size_t length,const TitleMatchQuery *query) {
    if(!name || !query || !query->length) return PICKER_NO_MATCH;
    if(query->length<=length) {
        size_t end=title_match_find(name,0,length,query->bytes,query->prefix,query->length);
        if(end!=SIZE_MAX) {
            if(length==query->length) return PICKER_EXACT;
            return end==query->length?PICKER_PREFIX:PICKER_SUBSTRING;
        }
    }
    if(query->word_count<2) return PICKER_NO_MATCH;
    size_t pos=0;
    for(size_t i=0;i<query->word_count;i++) {
        size_t start=query->words[i].start;
        pos=title_match_find(name,pos,length,query->bytes+start,query->word_prefix+start,query->words[i].length);
        if(pos==SIZE_MAX) return PICKER_NO_MATCH;
    }
    return PICKER_WORDS;
}

static inline unsigned article_picker_rank(const char *filename,const TitleMatchQuery *query) {
    return title_match_rank(filename,article_picker_title_length(filename),query);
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

    TitleMatchQuery term;
    if(!title_match_prepare(&term,query)) return 0;

    size_t counts[PICKER_NO_MATCH]={0},first=files->count;
    for(size_t i=0;i<files->count;i++) {
        unsigned rank=article_picker_rank(files->names[i],&term);
        if(rank<PICKER_NO_MATCH) {
            ++counts[rank];
            if(first==files->count) first=i;
        }
    }
    size_t next[PICKER_NO_MATCH],total=0;
    for(unsigned rank=0;rank<PICKER_NO_MATCH;rank++) {
        next[rank]=total; total+=counts[rank];
    }
    if(capacity>total) capacity=total;
    /* Place each result directly in its rank's range. The second scan stops
     * as soon as the caller's visible rows are filled. */
    size_t filled=0;
    for(size_t i=first;i<files->count && filled<capacity;i++) {
        unsigned rank=article_picker_rank(files->names[i],&term);
        if(rank<PICKER_NO_MATCH && next[rank]<capacity) {
            indices[next[rank]++]=i;
            ++filled;
        }
    }
    return total;
}
#endif
