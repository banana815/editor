#include "article_history.h"
#include "note_store.h"
#include <stdint.h>
#include <string.h>

void ce_history_reset(CeArticleHistory *h) {
    if(h) memset(h,0,sizeof *h);
}

bool ce_history_visit(CeArticleHistory *h,const char *name) {
    if(!h || !note_store_valid_name(name)) return false;
    if(h->current && !strcmp(h->names[h->cursor],name)) return true;
    /* name may itself be a borrowed entry. Branch truncation or eviction can
     * move that storage before the new name is installed. */
    char copy[sizeof h->names[0]];
    size_t length=strlen(name)+1;
    memcpy(copy,name,length);
    size_t keep=h->cursor+(h->current?1:0);
    if(!keep || strcmp(h->names[keep-1],copy)) {
        if(keep==CE_ARTICLE_HISTORY_LIMIT) {
            --keep;
            memmove(h->names,h->names+1,keep*sizeof h->names[0]);
        }
        memcpy(h->names[keep++],copy,length);
    }
    h->count=keep; h->cursor=keep-1; h->current=true;
    return true;
}

static size_t target(const CeArticleHistory *h,int step) {
    if(!h) return SIZE_MAX;
    if(step==-1) return h->cursor?h->cursor-1:SIZE_MAX;
    if(step!=1) return SIZE_MAX;
    size_t index=h->cursor+(h->current?1:0);
    return index<h->count?index:SIZE_MAX;
}

const char *ce_history_peek(const CeArticleHistory *h,int step) {
    size_t index=target(h,step);
    return index==SIZE_MAX?NULL:h->names[index];
}

bool ce_history_commit(CeArticleHistory *h,int step,const char *name) {
    size_t index=target(h,step);
    if(index==SIZE_MAX || !name || strcmp(name,h->names[index])) return false;
    h->cursor=index; h->current=true;
    return true;
}

bool ce_history_forget(CeArticleHistory *h,const char *name) {
    if(!h || !note_store_valid_name(name)) return false;
    char removed[sizeof h->names[0]];
    memcpy(removed,name,strlen(name)+1);
    size_t used=0,cursor=0;
    bool current=false,found=false;
    for(size_t i=0;i<h->count;i++) {
        if(!strcmp(h->names[i],removed)) { found=true; continue; }
        if(!used || strcmp(h->names[used-1],h->names[i])) {
            if(used!=i) memcpy(h->names[used],h->names[i],sizeof h->names[0]);
            used++;
        }
        if(i<h->cursor) cursor=used;
        else if(h->current && i==h->cursor) { cursor=used-1; current=true; }
    }
    h->count=used; h->cursor=cursor; h->current=current;
    return found;
}
