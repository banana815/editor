#include "document_search.h"
#include "cJSON.h"
#include "csl_json.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Match { size_t start, end; } Match;
typedef struct Matches { Match *items; size_t count, capacity; } Matches;
static bool problem(char *error,size_t capacity,const char *message) {
    if(error && capacity) snprintf(error,capacity,"%s",message);
    return false;
}
static unsigned char search_byte(unsigned char c,unsigned flags) {
    return !(flags&CE_SEARCH_CASE_SENSITIVE) && c>='A' && c<='Z' ? (unsigned char)(c+32) : c;
}
static bool ascii_word(unsigned char c) {
    return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_';
}
static bool text_valid(const char *s,bool empty) {
    if(!s || (!empty && !*s)) return false;
    const unsigned char *p=(const unsigned char *)s;
    while(*p) {
        uint32_t c=*p++; unsigned n=0;
        if(c<0x80) { if(c=='\r' || c=='\n') return false; continue; }
        if(c>=0xc2 && c<=0xdf) { c&=31; n=1; }
        else if(c>=0xe0 && c<=0xef) { c&=15; n=2; }
        else if(c>=0xf0 && c<=0xf4) { c&=7; n=3; }
        else return false;
        for(unsigned i=0;i<n;i++) { if((*p&0xc0)!=0x80) return false; c=(c<<6)|(*p++&63); }
        if((n==1 && c<0x80) || (n==2 && c<0x800) || (n==3 && c<0x10000) ||
           c>0x10ffff || (c>=0xd800 && c<=0xdfff) || c==0xfffc || c==0x2028 || c==0x2029) return false;
    }
    return true;
}
bool ce_document_search_query_valid(const char *query) { return text_valid(query,false); }
static bool append_match(Matches *matches,size_t start,size_t end) {
    if(matches->count==matches->capacity) {
        size_t capacity=matches->capacity?matches->capacity*2:16;
        if(capacity<matches->capacity || capacity>SIZE_MAX/sizeof(Match)) return false;
        Match *items=realloc(matches->items,capacity*sizeof *items);
        if(!items) return false;
        matches->items=items; matches->capacity=capacity;
    }
    matches->items[matches->count++]=(Match){start,end}; return true;
}
/* Stream KMP matches. Counting and navigation need only the query's prefix
 * table, even for an article with millions of occurrences. */
typedef struct {
    const CeDocument *doc;
    const unsigned char *text,*query;
    size_t length,*prefix,blocks,next_block,offset,matched;
    CeBlockInfo block;
    unsigned flags;
} Search;
static bool search_init(Search *s,const CeDocument *doc,const char *query,unsigned flags) {
    if(!doc || !text_valid(query,false)) return false;
    s->doc=doc; s->query=(const unsigned char *)query; s->text=(const unsigned char *)ce_document_text(doc);
    s->length=strlen(query); s->flags=flags;
    if(s->length>ce_document_length(doc)) return true;
    if(s->length>SIZE_MAX/sizeof *s->prefix) return false;
    s->prefix=malloc(s->length*sizeof *s->prefix);
    if(!s->prefix) return false;
    s->prefix[0]=0;
    for(size_t i=1,k=0;i<s->length;i++) {
        unsigned char c=search_byte(s->query[i],flags);
        while(k && c!=search_byte(s->query[k],flags)) k=s->prefix[k-1];
        if(c==search_byte(s->query[k],flags)) ++k;
        s->prefix[i]=k;
    }
    s->blocks=ce_document_block_count(doc);
    return true;
}
static bool search_match(Search *s,bool overlapping,Match *match) {
    for(;;) {
        while(s->offset>=s->block.end) {
            if(s->next_block==s->blocks) return false;
            ce_document_block_info(s->doc,s->next_block++,&s->block);
            s->offset=s->block.start; s->matched=0;
            /* Atomic blocks contain only U+FFFC, which queries cannot contain. */
        }
        unsigned char c=search_byte(s->text[s->offset++],s->flags);
        while(s->matched && c!=search_byte(s->query[s->matched],s->flags)) s->matched=s->prefix[s->matched-1];
        if(c==search_byte(s->query[s->matched],s->flags)) ++s->matched;
        if(s->matched!=s->length) continue;
        size_t end=s->offset,start=end-s->length;
        s->matched=s->prefix[s->length-1];
        /* A complete valid UTF-8 query starts and ends on scalar boundaries.
         * Both the lead and final byte of every non-ASCII neighbor are >= 128. */
        if((s->flags&CE_SEARCH_WHOLE_WORD) &&
           ((start>s->block.start && ascii_word(s->text[start-1])) ||
            (end<s->block.end && ascii_word(s->text[end])))) continue;
        if(!overlapping) s->matched=0;
        *match=(Match){start,end}; return true;
    }
}
static bool select_match(Search *s,size_t from,bool backward,bool wrap,Match *out) {
    Match hit,chosen={0},wrapped={0};
    while(search_match(s,true,&hit)) {
        if(backward) {
            if(hit.start<from) chosen=hit;
            else if(chosen.end || !wrap) break;
            wrapped=hit;
        } else {
            if(hit.start>=from) { chosen=hit; break; }
            if(!wrapped.end) wrapped=hit;
        }
    }
    if(!chosen.end && wrap) chosen=wrapped;
    if(!chosen.end) return false;
    *out=chosen; return true;
}
bool ce_document_search_next_ex(const CeDocument *doc,const char *query,size_t from,
    bool backward,bool wrap,unsigned flags,size_t *start,size_t *end) {
    Search s={0}; Match match;
    if(!search_init(&s,doc,query,flags)) return false;
    bool found=select_match(&s,from,backward,wrap,&match);
    free(s.prefix);
    if(!found) return false;
    if(start) *start=match.start;
    if(end) *end=match.end;
    return true;
}
bool ce_document_search_count(const CeDocument *doc,const char *query,size_t caret,
    unsigned flags,size_t *total_out,size_t *current_index_out) {
    Search s={0}; Match match; size_t total=0,index=0;
    if(!search_init(&s,doc,query,flags)) return false;
    while(search_match(&s,true,&match)) {
        ++total;
        if(match.start<=caret) index=total;
    }
    free(s.prefix);
    if(total_out) *total_out=total;
    if(current_index_out) *current_index_out=index;
    return true;
}
bool ce_document_search_next(const CeDocument *doc,const char *query,size_t from,
                             bool wrap,size_t *start,size_t *end) {
    if(!doc || !text_valid(query,false)) return false;
    /* No allocation is needed for article lookup. A validated single-line
     * query cannot match the LF separators or U+FFFC atomic placeholders. */
    size_t found_start,found_end;
    if(!ce_document_find(doc,query,from,false,&found_start,&found_end) || (!wrap && found_start<from)) return false;
    if(start) *start=found_start;
    if(end) *end=found_end;
    return true;
}

typedef struct Transform {
    const CeDocument *doc;
    const Match *matches;
    size_t count, match, block;
    const char *replacement;
    size_t replacement_length;
} Transform;
static const char *node_type(const cJSON *node) {
    const cJSON *type=cJSON_GetObjectItemCaseSensitive(node,"type");
    return cJSON_IsString(type)?type->valuestring:"";
}
static bool transform_text(Transform *t,cJSON *node,size_t start,size_t length) {
    while(t->match<t->count && t->matches[t->match].end<=start) ++t->match;
    size_t first=t->match,end=start+length,new_length=length;
    for(size_t i=first;i<t->count && t->matches[i].start<end;i++) {
        size_t left=t->matches[i].start>start?t->matches[i].start:start;
        size_t right=t->matches[i].end<end?t->matches[i].end:end;
        new_length-=right-left;
        if(t->matches[i].start>=start) {
            if(t->replacement_length>SIZE_MAX-new_length-1) return false;
            new_length+=t->replacement_length;
        }
    }
    if(first==t->count || t->matches[first].start>=end) return true;
    char *out=malloc(new_length+1); if(!out) return false;
    const cJSON *field=cJSON_GetObjectItemCaseSensitive(node,"text");
    const char *text=field->valuestring; size_t read=0,written=0;
    for(size_t i=first;i<t->count && t->matches[i].start<end;i++) {
        size_t left=t->matches[i].start>start?t->matches[i].start-start:0;
        size_t right=t->matches[i].end<end?t->matches[i].end-start:length;
        memcpy(out+written,text+read,left-read); written+=left-read;
        if(t->matches[i].start>=start) { memcpy(out+written,t->replacement,t->replacement_length); written+=t->replacement_length; }
        read=right;
    }
    memcpy(out+written,text+read,length-read); written+=length-read; out[written]=0;
    cJSON *value=cJSON_CreateString(out); free(out);
    if(!value) return false;
    if(!cJSON_ReplaceItemInObjectCaseSensitive(node,"text",value)) { cJSON_Delete(value); return false; }
    return true;
}
static bool transform_inline(Transform *t,cJSON *node,size_t *offset,unsigned depth) {
    if(depth>128) return false;
    const char *type=node_type(node);
    if(!strcmp(type,"text")) {
        const cJSON *field=cJSON_GetObjectItemCaseSensitive(node,"text");
        if(!cJSON_IsString(field)) return false;
        size_t length=strlen(field->valuestring),start=*offset; *offset+=length;
        return transform_text(t,node,start,length);
    }
    if(!strcmp(type,"hardBreak")) { ++*offset; return true; }
    cJSON *child; cJSON_ArrayForEach(child,cJSON_GetObjectItemCaseSensitive(node,"content"))
        if(!transform_inline(t,child,offset,depth+1)) return false;
    return true;
}
static bool transform_blocks(Transform *t,cJSON *node,unsigned depth) {
    if(depth>128) return false;
    const char *type=node_type(node);
    bool editable=!strcmp(type,"paragraph") || !strcmp(type,"heading") || !strcmp(type,"codeBlock");
    bool leaf=editable || !strcmp(type,"zoteroCitationBlock") || !strcmp(type,"zoteroEndnoteSection") ||
        !strcmp(type,"image") || !strcmp(type,"horizontalRule") || !strcmp(type,"table") ||
        (!cJSON_GetObjectItemCaseSensitive(node,"content") && strcmp(type,"doc"));
    if(leaf) {
        CeBlockInfo block; if(!ce_document_block_info(t->doc,t->block++,&block)) return false;
        size_t offset=block.start;
        return !editable || (transform_inline(t,node,&offset,0) && offset==block.end);
    }
    cJSON *child; cJSON_ArrayForEach(child,cJSON_GetObjectItemCaseSensitive(node,"content"))
        if(!transform_blocks(t,child,depth+1)) return false;
    return true;
}
bool ce_document_search_replace_ex(CeDocument *doc,const char *query,const char *replacement,
    size_t from,bool all,unsigned flags,size_t *count,size_t *cursor,char *error,size_t capacity) {
    if(!doc || !text_valid(query,false) || !text_valid(replacement,true))
        return problem(error,capacity,"请输入有效的单行查找文字；替换内容可留空");
    Matches matches={0};
    Search s={0}; Match hit;
    bool ready=search_init(&s,doc,query,flags);
    if(ready && all) {
        while(ready && search_match(&s,false,&hit)) ready=append_match(&matches,hit.start,hit.end);
    } else if(ready && select_match(&s,from,false,true,&hit)) ready=append_match(&matches,hit.start,hit.end);
    free(s.prefix);
    if(!ready) { free(matches.items); return problem(error,capacity,"内存不足，原文保持不变"); }
    if(!matches.count) { free(matches.items); if(count) *count=0; if(cursor) *cursor=from; return true; }
    char *json=ce_document_export_json(doc); cJSON *root=NULL;
    bool ok=json && ce_csl_json_parse_strict(json,strlen(json),&root,error,capacity); free(json);
    Transform transform={doc,matches.items,matches.count,0,0,replacement,strlen(replacement)};
    if(ok) ok=transform_blocks(&transform,root,0) && transform.block==ce_document_block_count(doc);
    char *result=ok?ce_csl_json_print_exact(root):NULL;
    cJSON_Delete(root);
    if(!result) { free(matches.items); return problem(error,capacity,"无法准备替换结果，原文保持不变"); }
    ok=ce_document_apply_json(doc,result); cJSON_free(result);
    if(ok) {
        size_t position=matches.items[matches.count-1].end;
        for(size_t i=0;i<matches.count;i++) position-=matches.items[i].end-matches.items[i].start;
        position+=matches.count*transform.replacement_length;
        if(count) *count=matches.count; if(cursor) *cursor=position;
    } else problem(error,capacity,ce_document_error(doc));
    free(matches.items); return ok;
}
bool ce_document_search_replace(CeDocument *doc,const char *query,const char *replacement,
    size_t from,bool all,size_t *count,size_t *cursor,char *error,size_t capacity) {
    return ce_document_search_replace_ex(doc,query,replacement,from,all,CE_SEARCH_NONE,count,cursor,error,capacity);
}
