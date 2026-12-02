#include "writing_positions.h"
#include "csl_json.h"
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { POSITIONS_LIMIT=32*1024 };

uint64_t ce_positions_fingerprint(const char *text,size_t length) {
    uint64_t hash=UINT64_C(14695981039346656037);
    if(!text && length) return 0;
    for(size_t i=0;i<length;i++) hash=(hash^(unsigned char)text[i])*UINT64_C(1099511628211);
    return hash;
}
static size_t entry_index(const CeWritingPositions *s,const char *name) {
    for(size_t i=0;i<s->count;i++) if(!strcmp(s->entries[i].name,name)) return i;
    return s->count;
}
const char *ce_positions_active(const CeWritingPositions *s) {
    return s && s->count?s->entries[0].name:NULL;
}
const CeWritingPosition *ce_positions_find(const CeWritingPositions *s,const char *name) {
    if(!s || !name) return NULL;
    size_t i=entry_index(s,name);
    return i<s->count?&s->entries[i].position:NULL;
}
static bool valid(const CeWritingPosition *p) {
    return p && p->length<=INT_MAX && p->cursor>=0 && (size_t)p->cursor<=p->length &&
        p->anchor>=0 && (size_t)p->anchor<=p->length && isfinite(p->anchor_delta) &&
        fabsf(p->anchor_delta)<=16777216 &&
        ((p->highlight1==-1 && p->highlight2==-1) ||
         (p->highlight1>=0 && p->highlight2>=0 &&
          (size_t)p->highlight1<=p->length && (size_t)p->highlight2<=p->length));
}
static bool equal(const CeWritingPosition *a,const CeWritingPosition *b) {
    return a->length==b->length && a->fingerprint==b->fingerprint && a->cursor==b->cursor &&
        a->highlight1==b->highlight1 && a->highlight2==b->highlight2 && a->anchor==b->anchor &&
        a->anchor_delta==b->anchor_delta && a->trailing==b->trailing &&
        a->manual==b->manual && a->caret_visible==b->caret_visible;
}
bool ce_positions_remember(CeWritingPositions *s,const char *name,const CeWritingPosition *p) {
    if(!s || !note_store_valid_name(name) || !valid(p)) return false;
    size_t i=entry_index(s,name);
    if(s->count && !i && equal(&s->entries[0].position,p)) return false;
    /* Arguments may refer to entries which the MRU rotation will move. */
    CeWritingPositionEntry first={.position=*p};
    memcpy(first.name,name,strlen(name)+1);
    if(i==s->count && s->count<CE_POSITION_COUNT) ++s->count;
    if(i==CE_POSITION_COUNT) --i;
    memmove(s->entries+1,s->entries,i*sizeof *s->entries);
    s->entries[0]=first; s->dirty=true;
    return true;
}
void ce_positions_forget(CeWritingPositions *s,const char *name) {
    if(!s || !name) return;
    size_t i=entry_index(s,name);
    if(i==s->count) return;
    --s->count;
    memmove(s->entries+i,s->entries+i+1,(s->count-i)*sizeof *s->entries);
    s->entries[s->count]=(CeWritingPositionEntry){0}; s->dirty=true;
}
void ce_positions_close(CeWritingPositions *s) {
    if(!s) return;
    note_store_destroy(&s->sidecar); memset(s,0,sizeof *s);
}
static const cJSON *field(const cJSON *obj,const char *key) {
    return cJSON_GetObjectItemCaseSensitive(obj,key);
}
static bool integer(const cJSON *object,const char *key,int *out) {
    const cJSON *v=field(object,key);
    if(!cJSON_IsNumber(v) || !isfinite(v->valuedouble) || v->valuedouble<-1 ||
       v->valuedouble>INT_MAX || v->valuedouble!=trunc(v->valuedouble)) return false;
    *out=(int)v->valuedouble; return true;
}
static bool boolean(const cJSON *object,const char *key,bool *out) {
    const cJSON *v=field(object,key);
    if(!cJSON_IsBool(v)) return false;
    *out=cJSON_IsTrue(v); return true;
}
static bool decode(const cJSON *obj,CeWritingPositionEntry *entry) {
    const cJSON *name=field(obj,"name"),*hash=field(obj,"fingerprint"),*delta=field(obj,"anchorDelta");
    if(!cJSON_IsString(name) || !note_store_valid_name(name->valuestring) ||
       !cJSON_IsString(hash) || strlen(hash->valuestring)!=16 || !cJSON_IsNumber(delta) ||
       !isfinite(delta->valuedouble) || fabs(delta->valuedouble)>16777216) return false;
    CeWritingPosition p={0};
    for(size_t i=0;i<16;i++) {
        unsigned char c=(unsigned char)hash->valuestring[i];
        unsigned d;
        if(c>='0' && c<='9') d=c-'0';
        else if(c>='a' && c<='f') d=c-'a'+10;
        else return false;
        p.fingerprint=(p.fingerprint<<4)|d;
    }
    int length;
    if(!integer(obj,"length",&length) || length<0 || !integer(obj,"cursor",&p.cursor) ||
       !integer(obj,"highlight1",&p.highlight1) || !integer(obj,"highlight2",&p.highlight2) ||
       !integer(obj,"anchor",&p.anchor) || !boolean(obj,"trailing",&p.trailing) ||
       !boolean(obj,"manual",&p.manual) || !boolean(obj,"caretVisible",&p.caret_visible)) return false;
    p.length=(size_t)length; p.anchor_delta=(float)delta->valuedouble;
    if(!valid(&p)) return false;
    memcpy(entry->name,name->valuestring,strlen(name->valuestring)+1);
    entry->position=p;
    return true;
}
bool ce_positions_open(CeWritingPositions *s,const char *root) {
    if(!s) return false;
    ce_positions_close(s);
    if(!root || !*root) return false;
    const char suffix[]="/.notelab-recovery";
    size_t length=strlen(root);
    if(length>SIZE_MAX-sizeof suffix) return false;
    char *path=malloc(length+sizeof suffix);
    if(!path) return false;
    memcpy(path,root,length); memcpy(path+length,suffix,sizeof suffix);
    NoteResult opened=note_store_init(&s->sidecar,path); free(path);
    if(opened!=NOTE_OK) return false;
    char *bytes=NULL; size_t size=0;
    NoteResult read=note_store_read_limited(&s->sidecar,"positions.json",POSITIONS_LIMIT,&bytes,&size);
    if(read!=NOTE_OK && read!=NOTE_NOT_FOUND) return false;
    s->writable=true;
    if(read==NOTE_NOT_FOUND) return true;
    cJSON *tree=NULL;
    bool ok=ce_csl_json_parse_strict_with_limit(bytes,size,POSITIONS_LIMIT,&tree,NULL,0);
    note_store_free(bytes);
    const cJSON *version=field(tree,"version"),*articles=field(tree,"articles");
    if(version && (!cJSON_IsNumber(version) || version->valuedouble!=1)) s->writable=false;
    ok=ok && cJSON_IsObject(tree) && cJSON_IsNumber(version) && version->valuedouble==1 && cJSON_IsArray(articles);
    if(ok) {
        const cJSON *row;
        cJSON_ArrayForEach(row,articles) {
            if(s->count==CE_POSITION_COUNT || !decode(row,&s->entries[s->count]) ||
               entry_index(s,s->entries[s->count].name)<s->count) { ok=false; break; }
            ++s->count;
        }
    }
    cJSON_Delete(tree);
    if(!ok) s->count=0;
    return ok;
}
static bool encode(cJSON *array,const CeWritingPositionEntry *e) {
    const CeWritingPosition *p=&e->position;
    char hex[17]; snprintf(hex,sizeof hex,"%016" PRIx64,p->fingerprint);
    cJSON *row=cJSON_CreateObject();
    if(!row) return false;
    if(!cJSON_AddItemToArray(array,row)) { cJSON_Delete(row); return false; }
    return cJSON_AddStringToObject(row,"name",e->name) && cJSON_AddStringToObject(row,"fingerprint",hex) &&
        cJSON_AddNumberToObject(row,"length",(double)p->length) && cJSON_AddNumberToObject(row,"cursor",p->cursor) &&
        cJSON_AddNumberToObject(row,"highlight1",p->highlight1) && cJSON_AddNumberToObject(row,"highlight2",p->highlight2) &&
        cJSON_AddNumberToObject(row,"anchor",p->anchor) && cJSON_AddNumberToObject(row,"anchorDelta",p->anchor_delta) &&
        cJSON_AddBoolToObject(row,"trailing",p->trailing) && cJSON_AddBoolToObject(row,"manual",p->manual) &&
        cJSON_AddBoolToObject(row,"caretVisible",p->caret_visible);
}
bool ce_positions_flush(CeWritingPositions *s) {
    if(!s) return false;
    if(!s->dirty) return true;
    if(!s->writable) return false;
    cJSON *obj=cJSON_CreateObject();
    cJSON *articles=obj && cJSON_AddNumberToObject(obj,"version",1)?cJSON_AddArrayToObject(obj,"articles"):NULL;
    bool ok=articles!=NULL;
    for(size_t i=0;ok && i<s->count;i++) ok=encode(articles,&s->entries[i]);
    char *json=ok?ce_csl_json_print_exact_with_limit(obj,POSITIONS_LIMIT):NULL;
    cJSON_Delete(obj);
    if(!json) return false;
    ok=note_store_upsert(&s->sidecar,"positions.json",json,strlen(json))==NOTE_OK;
    cJSON_free(json);
    if(ok) s->dirty=false;
    return ok;
}
