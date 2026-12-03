#include "writing_appearance.h"
#include "csl_json.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { APPEARANCE_LIMIT=16*1024 };
static const char filename[]="appearance.json";
static const CeWritingAppearance defaults={.font_points=CE_WRITING_FONT_DEFAULT};

static bool valid(const CeWritingAppearance *v) {
    return v && !(v->sentence_focus && v->paragraph_focus) && v->font_points>=CE_WRITING_FONT_MIN && v->font_points<=CE_WRITING_FONT_MAX &&
           v->typewriter_band>=-1 && v->typewriter_band<=1 &&
           v->column_width>=-1 && v->column_width<=1 && v->line_spacing>=-1 && v->line_spacing<=1;
}
bool ce_appearance_equal(const CeWritingAppearance *a,const CeWritingAppearance *b) {
    return a && b && a->font_points==b->font_points && a->typewriter_band==b->typewriter_band &&
           a->typewriter==b->typewriter && a->paragraph_focus==b->paragraph_focus &&
           a->sentence_focus==b->sentence_focus && a->sort_modified==b->sort_modified && a->dark==b->dark &&
           a->line_marker==b->line_marker && a->column_width==b->column_width && a->line_spacing==b->line_spacing;
}
static bool integer(const cJSON *obj,const char *key,int lo,int hi,int *out) {
    const cJSON *v=cJSON_GetObjectItemCaseSensitive(obj,key);
    if(!v) return true;
    if(!cJSON_IsNumber(v) || v->valuedouble<lo || v->valuedouble>hi || v->valueint!=v->valuedouble) return false;
    *out=v->valueint; return true;
}
static bool boolean(const cJSON *obj,const char *key,bool *out) {
    const cJSON *v=cJSON_GetObjectItemCaseSensitive(obj,key);
    if(!v) return true;
    if(!cJSON_IsBool(v)) return false;
    *out=cJSON_IsTrue(v); return true;
}

typedef struct { char *bytes; size_t size; cJSON *object; CeWritingAppearance value; } AppearanceFile;
static void release(AppearanceFile *f) {
    note_store_free(f->bytes); cJSON_Delete(f->object);
}
/* The strict parser already validated all nesting, strings and escapes.
 * Find top-level member separators to preserve extension values verbatim,
 * including numbers outside the precision of a double. */
static size_t member_end(const char *s,size_t start,size_t size) {
    unsigned depth=0;
    bool quoted=false;
    for(size_t i=start;i<size;i++) {
        char c=s[i];
        if(quoted) {
            if(c=='\\') i++;
            else if(c=='"') quoted=false;
        } else if(c=='"') quoted=true;
        else if(c=='{' || c=='[') depth++;
        else if(c=='}' || c==']') {
            if(!depth) return i;
            depth--;
        } else if(c==',' && !depth) return i;
    }
    return size;
}
/* Check original number tokens before cJSON's double conversion can round a
 * future version or a fractional setting into an accepted integer. */
static bool exact_integers(const AppearanceFile *f) {
    size_t start=(size_t)(strchr(f->bytes,'{')-f->bytes)+1;
    const cJSON *member;
    cJSON_ArrayForEach(member,f->object) {
        size_t end=member_end(f->bytes,start,f->size);
        if(!strcmp(member->string,"version") || !strcmp(member->string,"fontPoints") ||
           !strcmp(member->string,"typewriterBand") || !strcmp(member->string,"columnWidth") ||
           !strcmp(member->string,"lineSpacing")) {
            /* None of these decoded key names contains a colon. */
            const char *token=strchr(f->bytes+start,':')+1;
            cJSON *number=NULL; bool exact=false;
            bool ok=ce_csl_json_parse_strict_with_numbers(token,(size_t)(f->bytes+end-token),&number,&exact,NULL,0);
            cJSON_Delete(number);
            if(!ok || !exact) return false;
        }
        start=end+1;
    }
    return true;
}
static bool read_file(CeAppearanceStore *s,AppearanceFile *f) {
    f->value=defaults;
    NoteResult r=note_store_read_limited(&s->sidecar,filename,APPEARANCE_LIMIT,&f->bytes,&f->size);
    if(r==NOTE_NOT_FOUND) return true;
    if(r!=NOTE_OK || !ce_csl_json_parse_strict_with_limit(f->bytes,f->size,APPEARANCE_LIMIT,
        &f->object,s->sidecar.error,sizeof s->sidecar.error)) return false;
    const cJSON *version=cJSON_GetObjectItemCaseSensitive(f->object,"version");
    bool ok=cJSON_IsObject(f->object) && cJSON_IsNumber(version) && version->valuedouble==1 &&
        integer(f->object,"fontPoints",CE_WRITING_FONT_MIN,CE_WRITING_FONT_MAX,&f->value.font_points) &&
        integer(f->object,"typewriterBand",-1,1,&f->value.typewriter_band) &&
        integer(f->object,"columnWidth",-1,1,&f->value.column_width) &&
        integer(f->object,"lineSpacing",-1,1,&f->value.line_spacing) &&
        boolean(f->object,"typewriter",&f->value.typewriter) &&
        boolean(f->object,"paragraphFocus",&f->value.paragraph_focus) &&
        boolean(f->object,"sentenceFocus",&f->value.sentence_focus) &&
        boolean(f->object,"sortByModified",&f->value.sort_modified) &&
        boolean(f->object,"dark",&f->value.dark) &&
        boolean(f->object,"lineMarker",&f->value.line_marker) && exact_integers(f);
    /* An older editor can turn paragraph focus back on while preserving the
     * sentenceFocus extension. Honour its explicit choice on reopening. */
    if(f->value.paragraph_focus) f->value.sentence_focus=false;
    return ok;
}

void ce_appearance_close(CeAppearanceStore *s) {
    if(s) { note_store_destroy(&s->sidecar); *s=(CeAppearanceStore){.value=defaults}; }
}
bool ce_appearance_open(CeAppearanceStore *s,const char *root) {
    if(!s) return false;
    ce_appearance_close(s);
    if(!root || !*root) return false;
    const char suffix[]="/.notelab-recovery";
    size_t n=strlen(root);
    if(n>SIZE_MAX-sizeof suffix) return false;
    char *path=malloc(n+sizeof suffix);
    if(!path) return false;
    memcpy(path,root,n); memcpy(path+n,suffix,sizeof suffix);
    NoteResult r=note_store_init(&s->sidecar,path);
    free(path);
    if(r!=NOTE_OK) return false;
    AppearanceFile f={0};
    s->writable=read_file(s,&f);
    if(s->writable) s->value=f.value;
    release(&f);
    return s->writable;
}

static bool known(const char *name) {
    static const char *const keys[]={"version","fontPoints","typewriterBand","typewriter","paragraphFocus","sentenceFocus","sortByModified","dark","lineMarker","columnWidth","lineSpacing"};
    for(size_t i=0;i<sizeof keys/sizeof *keys;i++) if(!strcmp(name,keys[i])) return true;
    return false;
}

static char *encode(const AppearanceFile *f,const CeWritingAppearance *v,size_t *size) {
    char *result=malloc(APPEARANCE_LIMIT+1);
    if(!result) return NULL;
    int n=snprintf(result,APPEARANCE_LIMIT+1,
        "{\"version\":1,\"fontPoints\":%d,\"typewriterBand\":%d,\"typewriter\":%s,\"paragraphFocus\":%s,\"sentenceFocus\":%s,\"sortByModified\":%s,\"dark\":%s,\"lineMarker\":%s,\"columnWidth\":%d,\"lineSpacing\":%d",
        v->font_points,v->typewriter_band,v->typewriter?"true":"false",v->paragraph_focus?"true":"false",
        v->sentence_focus?"true":"false",v->sort_modified?"true":"false",v->dark?"true":"false",
        v->line_marker?"true":"false",v->column_width,v->line_spacing);
    size_t used=(size_t)n;
    if(f->object) {
        size_t start=(size_t)(strchr(f->bytes,'{')-f->bytes)+1;
        const cJSON *member;
        cJSON_ArrayForEach(member,f->object) {
            size_t end=member_end(f->bytes,start,f->size),len=end-start;
            if(!known(member->string)) {
                if(len+2>APPEARANCE_LIMIT-used) { free(result); return NULL; }
                result[used++]=',';
                memcpy(result+used,f->bytes+start,len);
                used+=len;
            }
            start=end+1;
        }
    }
    result[used++]='}'; result[used]=0; *size=used;
    return result;
}

bool ce_appearance_save(CeAppearanceStore *s,const CeWritingAppearance *v) {
    if(!s || !s->writable || !valid(v)) return false;
    if(ce_appearance_equal(&s->value,v)) return true;
    AppearanceFile f={0};
    bool ok=read_file(s,&f);
    if(ok) {
        /* Apply the fields changed by this instance to the latest valid file,
         * preserving independent updates from another window. */
        CeWritingAppearance merged=f.value;
        if(v->font_points!=s->value.font_points) merged.font_points=v->font_points;
        if(v->typewriter_band!=s->value.typewriter_band) merged.typewriter_band=v->typewriter_band;
        if(v->typewriter!=s->value.typewriter) merged.typewriter=v->typewriter;
        if(v->paragraph_focus!=s->value.paragraph_focus || v->sentence_focus!=s->value.sentence_focus) {
            merged.paragraph_focus=v->paragraph_focus;
            merged.sentence_focus=v->sentence_focus;
        }
        if(v->sort_modified!=s->value.sort_modified) merged.sort_modified=v->sort_modified;
        if(v->dark!=s->value.dark) merged.dark=v->dark;
        if(v->line_marker!=s->value.line_marker) merged.line_marker=v->line_marker;
        if(v->column_width!=s->value.column_width) merged.column_width=v->column_width;
        if(v->line_spacing!=s->value.line_spacing) merged.line_spacing=v->line_spacing;
        size_t size=0;
        char *json=encode(&f,&merged,&size);
        if(!json) ok=false;
        else if(f.object) ok=note_store_save(&s->sidecar,filename,json,size)==NOTE_OK;
        else ok=note_store_create(&s->sidecar,filename,json,size)==NOTE_OK;
        free(json);
    }
    release(&f);
    if(ok) s->value=*v;
    return ok;
}
