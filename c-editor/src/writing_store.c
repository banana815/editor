#include "writing_store.h"
#include "publish_styles.h"
#include "writing_internal.h"
#include "cJSON.h"
#include "csl_json.h"
#include "csl_unicode.h"
#include <utf8proc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <limits.h>

#define ARTICLE_LIMIT (16u*1024u*1024u)
#define CATALOG_LIMIT (16u*1024u*1024u)
#define SESSIONS_LIMIT (1024u*1024u)
#define PREFS_LIMIT (64u*1024u)
#define FILTERS_LIMIT (256u*1024u)
#define ORDER_LIMIT 1000000
/* A 16 MiB article may need six bytes per escaped control character. Metadata
 * is an object, not another escaped string. Readers and writers share this cap. */
#define ARCHIVE_LIMIT (6u*ARTICLE_LIMIT+CATALOG_LIMIT+1024u*1024u)
#define MAX_TIMESTAMP INT64_C(9007199254740991)
static char *duplicate(const char *s) { size_t n=strlen(s)+1; char *p=malloc(n); if(p) memcpy(p,s,n); return p; }
static bool fail(CeWritingStore *s,const char *error) { snprintf(s->error,sizeof s->error,"%s",error&&*error?error:"Writing storage failed"); return false; }
static const char *str(const cJSON *o,const char *key) { cJSON *n=cJSON_GetObjectItemCaseSensitive(o,key); return cJSON_IsString(n)?n->valuestring:NULL; }
static bool valid_label(const char *value,size_t maximum) {
    if(!value || strlen(value)>=maximum) return false;
    for(const unsigned char *p=(const unsigned char *)value;*p;p++) if(*p<32 || *p==127) return false;
    return true;
}
/* Empty is the ungrouped article / unrestricted filter. Named groups must be nonempty. */
static bool valid_folder_path(const char *path) {
    if(!valid_label(path,256) || strchr(path,'\\')) return false;
    if(!*path) return true;
    unsigned depth=0;
    const char *segment=path;
    for(;;) {
        size_t length=strcspn(segment,"/");
        if(++depth>8 || !length || (length==1 && *segment=='.') ||
           (length==2 && !memcmp(segment,"..",2))) return false;
        if(!segment[length]) return true;
        segment+=length+1;
    }
}
bool ce_writing_folder_matches(const char *article_folder,const char *filter_folder) {
    if(!filter_folder || !*filter_folder) return true;
    size_t n=strlen(filter_folder);
    return article_folder && !strncmp(article_folder,filter_folder,n) && (!article_folder[n] || article_folder[n]=='/');
}
static bool integer_between(const cJSON *value,double min,double max) {
    return cJSON_IsNumber(value) && isfinite(value->valuedouble) && value->valuedouble>=min &&
        value->valuedouble<=max && floor(value->valuedouble)==value->valuedouble;
}
static bool valid_short_synopsis(const char *text) {
    if(!text) return false;
    const utf8proc_uint8_t *p=(const utf8proc_uint8_t *)text;
    for(size_t count=0;*p;count++) {
        utf8proc_int32_t cp;
        utf8proc_ssize_t length=utf8proc_iterate(p,-1,&cp);
        if(length<1 || count>=CE_SYNOPSIS_MAX_CHARACTERS || cp<0x20 ||
           (cp>=0x7f && cp<=0x9f) || cp==0x2028 || cp==0x2029) return false;
        p+=length;
    }
    return true;
}
static bool integer(const cJSON *value,double maximum) {
    return integer_between(value,0,maximum);
}
static bool goal_decode(const cJSON *item,bool required,CeGroupGoal *out) {
    const cJSON *goal=cJSON_GetObjectItemCaseSensitive(item,"goal"),*unit=cJSON_GetObjectItemCaseSensitive(item,"goalUnit"),
        *mode=cJSON_GetObjectItemCaseSensitive(item,"goalMode"),*deadline=cJSON_GetObjectItemCaseSensitive(item,"goalDeadline");
    /* Older catalogs stored the unit as a string or opaque metadata. */
    bool words=!required && cJSON_IsString(unit) && !strcmp(unit->valuestring,"words");
    if(!required && (cJSON_IsString(unit) || cJSON_IsObject(unit))) unit=NULL;
    if(!cJSON_IsObject(item) || ((required || goal) && !integer(goal,10000000)) || (unit && !integer(unit,2)) ||
       (mode && !integer(mode,2)) || (deadline && !integer(deadline,(double)MAX_TIMESTAMP))) return false;
    if(out) *out=(CeGroupGoal){goal?(size_t)goal->valuedouble:0,unit?(unsigned)unit->valuedouble:words,
                               mode?(unsigned)mode->valuedouble:0,deadline?(int64_t)deadline->valuedouble:0};
    return true;
}
static bool valid_synopsis(const char *text,size_t capacity) {
    if(strlen(text)>=capacity) return false;
    for(const unsigned char *p=(const unsigned char *)text;*p;p++)
        if((*p<32 && *p!='\n') || *p==127) return false;
    return true; /* The strict JSON reader and writer also validate UTF-8. */
}
static bool article_decode(const cJSON *item,CeArticleInfo *out) {
    if(!cJSON_IsObject(item)) return false;
    CeArticleInfo info={0};
    CeGroupGoal goal;
    cJSON *folder=cJSON_GetObjectItemCaseSensitive(item,"folder"),*tags=cJSON_GetObjectItemCaseSensitive(item,"tags"),
        *status=cJSON_GetObjectItemCaseSensitive(item,"status"),*order=cJSON_GetObjectItemCaseSensitive(item,"order"),
        *pinned=cJSON_GetObjectItemCaseSensitive(item,"pinned"),*synopsis=cJSON_GetObjectItemCaseSensitive(item,"synopsis"),
        *material=cJSON_GetObjectItemCaseSensitive(item,"material");
    if(cJSON_IsObject(material)) material=NULL;
    if(cJSON_IsObject(synopsis)) synopsis=NULL;
    if((folder && (!cJSON_IsString(folder) || !valid_folder_path(folder->valuestring))) ||
       (tags && (!cJSON_IsString(tags) || !valid_label(tags->valuestring,sizeof info.tags))) ||
       (status && !integer(status,2)) || (order && !integer_between(order,-ORDER_LIMIT,ORDER_LIMIT)) ||
       (pinned && !cJSON_IsBool(pinned)) || (material && !cJSON_IsBool(material)) ||
       (synopsis && (!cJSON_IsString(synopsis) || !valid_synopsis(synopsis->valuestring,sizeof info.synopsis))) ||
       !goal_decode(item,false,&goal)) return false;
    if(folder) snprintf(info.folder,sizeof info.folder,"%s",folder->valuestring);
    if(tags) snprintf(info.tags,sizeof info.tags,"%s",tags->valuestring);
    if(status) info.status=(unsigned)status->valuedouble;
    if(order) info.order=(int32_t)order->valuedouble;
    if(synopsis) snprintf(info.synopsis,sizeof info.synopsis,"%s",synopsis->valuestring);
    info.material=cJSON_IsTrue(material);
    info.goal_words=goal.goal_unit==1;
    info.goal=goal.goal; info.goal_unit=goal.goal_unit; info.goal_mode=goal.goal_mode; info.goal_deadline=goal.goal_deadline;
    info.pinned=cJSON_IsTrue(pinned); if(out) *out=info; return true;
}
static bool catalog_valid(const cJSON *catalog) {
    cJSON *version=cJSON_GetObjectItemCaseSensitive(catalog,"version"),
        *articles=cJSON_GetObjectItemCaseSensitive(catalog,"articles"),
        *folders=cJSON_GetObjectItemCaseSensitive(catalog,"folders"),*goals=cJSON_GetObjectItemCaseSensitive(catalog,"groupGoals"),*entry;
    if(!cJSON_IsObject(catalog) || !integer(version,1) || version->valuedouble!=1 ||
       !cJSON_IsObject(articles) || !cJSON_IsArray(folders) || (goals && !cJSON_IsObject(goals))) return false;
    cJSON_ArrayForEach(entry,articles) if(!note_store_valid_name(entry->string) || !article_decode(entry,NULL)) return false;
    cJSON_ArrayForEach(entry,folders) if(!cJSON_IsString(entry) || !*entry->valuestring || !valid_folder_path(entry->valuestring)) return false;
    cJSON_ArrayForEach(entry,goals) if(!*entry->string || !valid_folder_path(entry->string) || !goal_decode(entry,true,NULL)) return false;
    return true;
}
static char *prepare_json(CeWritingStore *s,const cJSON *value,size_t limit) {
    char *bytes=ce_csl_json_print_exact_with_limit(value,limit); cJSON *check=NULL;
    if(!bytes || !ce_csl_json_parse_strict_with_limit(bytes,strlen(bytes),limit,&check,s->error,sizeof s->error)) {
        cJSON_free(bytes); fail(s,"Cannot prepare bounded valid recovery JSON; original preserved"); return NULL;
    }
    cJSON_Delete(check); return bytes;
}
static bool open_child(NoteStore *out,const char *root,const char *child) {
    size_t n=strlen(root)+strlen(child)+2; char *path=malloc(n); if(!path) return false;
    snprintf(path,n,"%s/%s",root,child); bool ok=note_store_init(out,path)==NOTE_OK; free(path); return ok;
}
static bool commit_catalog(CeWritingStore *s,cJSON *candidate,char *bytes) {
    NoteResult r=note_store_write_atomic(&s->catalog_store,"catalog.json",bytes,strlen(bytes));
    cJSON_free(bytes);
    if(r!=NOTE_OK) { cJSON_Delete(candidate); return fail(s,s->catalog_store.error); }
    cJSON_Delete(s->catalog); s->catalog=candidate; s->error[0]=0; return true;
}
static bool save_catalog(CeWritingStore *s,cJSON *candidate) {
    char *bytes=catalog_valid(candidate)?prepare_json(s,candidate,CATALOG_LIMIT):NULL;
    if(!bytes) { cJSON_Delete(candidate); return fail(s,"Invalid or unallocatable article catalog; original preserved"); }
    return commit_catalog(s,candidate,bytes);
}
static bool ensure_folders(cJSON *catalog,const char *extra);
bool ce_writing_store_open(CeWritingStore *s,const char *root) {
    if(!s || !root) return false;
    if(s->ready) return true;
    ce_writing_store_close(s);
    if(!open_child(&s->catalog_store,root,".notelab-writing") ||
       !open_child(&s->versions,root,".notelab-writing/versions") ||
       !open_child(&s->trash,root,".notelab-writing/trash")) {
        ce_writing_store_close(s); return fail(s,"Cannot open article history directory");
    }
    char *bytes=NULL; size_t length=0;
    NoteResult r=note_store_read_bounded(&s->catalog_store,"catalog.json",CATALOG_LIMIT,&bytes,&length);
    cJSON *catalog=NULL;
    if(r==NOTE_NOT_FOUND) {
        catalog=cJSON_CreateObject();
        if(!catalog || !cJSON_AddNumberToObject(catalog,"version",1) || !cJSON_AddObjectToObject(catalog,"articles") || !cJSON_AddArrayToObject(catalog,"folders")) { cJSON_Delete(catalog); catalog=NULL; }
    } else if(r==NOTE_OK) ce_csl_json_parse_strict(bytes,length,&catalog,s->error,sizeof s->error);
    note_store_free(bytes);
    if(!catalog_valid(catalog) || !ensure_folders(catalog,NULL)) {
        cJSON_Delete(catalog); ce_writing_store_close(s); return fail(s,"Article catalog is unreadable; original files preserved");
    }
    s->catalog=catalog; s->ready=true; return true;
}
void ce_writing_store_close(CeWritingStore *s) {
    if(!s) return;
    cJSON_Delete(s->catalog); s->catalog=NULL;
    note_store_destroy(&s->catalog_store); note_store_destroy(&s->versions); note_store_destroy(&s->trash);
    s->ready=false;
}
bool ce_writing_article_get(CeWritingStore *s,const char *name,CeArticleInfo *out) {
    if(!s || !s->ready || !out || !note_store_valid_name(name)) return false;
    cJSON *item=cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(s->catalog,"articles"),name);
    if(!item) { memset(out,0,sizeof *out); return true; }
    return article_decode(item,out)?true:fail(s,"Invalid article properties; preserved unchanged");
}
bool ce_writing_visit_articles(CeWritingStore *s,const NoteList *files,
                               CeWritingArticleVisitor visit,void *context) {
    if(!files || !visit || (s && !s->ready)) return false;
    const cJSON *articles=s?cJSON_GetObjectItemCaseSensitive(s->catalog,"articles"):NULL;
    const cJSON **matched=NULL;
    if(articles && articles->child && files->count) {
        matched=calloc(files->count,sizeof *matched);
        if(!matched) return fail(s,"Cannot index article properties");
        const cJSON *entry;
        cJSON_ArrayForEach(entry,articles) {
            size_t lo=0,hi=files->count;
            while(lo<hi) {
                size_t mid=lo+(hi-lo)/2;
                if(strcmp(files->names[mid],entry->string)<0) lo=mid+1; else hi=mid;
            }
            if(lo<files->count && !matched[lo] && !strcmp(files->names[lo],entry->string)) matched[lo]=entry;
        }
    }
    static const CeArticleInfo defaults={0};
    bool ok=true;
    for(size_t i=0;i<files->count && ok;i++) {
        if(matched && matched[i]) {
            CeArticleInfo info;
            if(!article_decode(matched[i],&info)) ok=fail(s,"Invalid article properties; preserved unchanged");
            else ok=visit(i,&info,context);
        } else ok=visit(i,&defaults,context);
    }
    free(matched);
    return ok;
}
static bool set_field(cJSON *item,const char *key,cJSON *value) {
    if(!value) return false;
    bool ok=cJSON_GetObjectItemCaseSensitive(item,key)?cJSON_ReplaceItemInObjectCaseSensitive(item,key,value):cJSON_AddItemToObject(item,key,value);
    if(!ok) cJSON_Delete(value);
    return ok;
}


static const cJSON *stored_synopsis(const CeWritingStore *s,const char *name) {
    if(!s || !s->ready || !name) return NULL;
    const cJSON *articles=cJSON_GetObjectItemCaseSensitive(s->catalog,"articles");
    return cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(articles,name),"synopsis");
}
const char *ce_writing_article_synopsis(const CeWritingStore *s,const char *name) {
    const cJSON *stored=stored_synopsis(s,name);
    /* Older catalogs may already use this name for opaque metadata. Keep the
     * original value in storage and only surface supported single-line text. */
    return cJSON_IsString(stored) && valid_short_synopsis(stored->valuestring)?stored->valuestring:"";
}
bool ce_writing_article_set_synopsis(CeWritingStore *s,const char *name,const char *text) {
    if(!s || !s->ready) return false;
    if(!note_store_valid_name(name)) return fail(s,"Invalid article name");
    if(!valid_short_synopsis(text)) return fail(s,"提要须为单行，最多 160 个字符");
    const cJSON *stored=stored_synopsis(s,name);
    if((!stored && !*text) || (*text && cJSON_IsString(stored) && !strcmp(text,stored->valuestring))) return true;
    cJSON *next=cJSON_Duplicate(s->catalog,true);
    cJSON *articles=cJSON_GetObjectItemCaseSensitive(next,"articles");
    cJSON *item=cJSON_GetObjectItemCaseSensitive(articles,name);
    if(!item && articles) item=cJSON_AddObjectToObject(articles,name);
    if(!item || (*text && !set_field(item,"synopsis",cJSON_CreateString(text)))) {
        cJSON_Delete(next); return fail(s,"Cannot prepare synopsis; original preserved");
    }
    if(!*text) cJSON_DeleteItemFromObjectCaseSensitive(item,"synopsis");
    return save_catalog(s,next);
}
static bool goal_valid(const CeGroupGoal *g) {
    return g && g->goal<=10000000 && g->goal_unit<=2 && g->goal_mode<=2 &&
        g->goal_deadline>=0 && g->goal_deadline<=MAX_TIMESTAMP;
}
static bool set_goal(cJSON *item,const CeGroupGoal *g,bool article) {
    return set_field(item,"goal",cJSON_CreateNumber((double)g->goal)) &&
        set_field(item,"goalUnit",article && g->goal_unit<2 ? cJSON_CreateString(g->goal_unit?"words":"characters") : cJSON_CreateNumber(g->goal_unit)) &&
        set_field(item,"goalMode",cJSON_CreateNumber(g->goal_mode)) &&
        set_field(item,"goalDeadline",cJSON_CreateNumber((double)g->goal_deadline));
}
static int compare_folder_paths(const void *left,const void *right) {
    const unsigned char *a=(const unsigned char *)*(const char *const *)left;
    const unsigned char *b=(const unsigned char *)*(const char *const *)right;
    while(*a && *a==*b) { ++a; ++b; }
    /* End of segment sorts before every legal label byte, including a space. */
    return (*a=='/'?1:*a)-(*b=='/'?1:*b);
}
/* The sorted paths of folders, articles and goals share a single traversal.
 * Only prefixes absent from the preceding path need to be emitted. Opening
 * an unordered v1 catalog normalizes its in-memory view without writing it. */
static bool ensure_folders(cJSON *catalog,const char *extra) {
    cJSON *folders=cJSON_GetObjectItemCaseSensitive(catalog,"folders"),*entry;
    if(extra) {
        if(!*extra) return true;
        cJSON_ArrayForEach(entry,folders) if(!strcmp(entry->valuestring,extra)) return true;
    }
    const cJSON *articles=cJSON_GetObjectItemCaseSensitive(catalog,"articles"),*goals=cJSON_GetObjectItemCaseSensitive(catalog,"groupGoals");
    size_t capacity=(size_t)cJSON_GetArraySize(folders)+cJSON_GetArraySize(articles)+cJSON_GetArraySize(goals)+1;
    const char **paths=malloc(capacity*sizeof *paths);
    if(!paths) return false;
    size_t count=0;
    cJSON_ArrayForEach(entry,folders) paths[count++]=entry->valuestring;
    cJSON_ArrayForEach(entry,articles) {
        const char *folder=str(entry,"folder");
        if(folder && *folder) paths[count++]=folder;
    }
    cJSON_ArrayForEach(entry,goals) paths[count++]=entry->string;
    if(extra) paths[count++]=extra;
    qsort(paths,count,sizeof *paths,compare_folder_paths);
    cJSON *sorted=cJSON_CreateArray();
    bool ok=sorted!=NULL;
    for(size_t i=0;ok && i<count;i++) {
        const char *previous=i?paths[i-1]:"";
        if(!strcmp(previous,paths[i])) continue;
        char prefix[256];
        memcpy(prefix,paths[i],strlen(paths[i])+1); /* All sources have passed valid_folder_path. */
        for(char *p=prefix;;p++) {
            if(*p && *p!='/') continue;
            char end=*p; *p=0;
            if(!ce_writing_folder_matches(previous,prefix)) {
                cJSON *value=cJSON_CreateString(prefix);
                if(!value || !cJSON_AddItemToArray(sorted,value)) { cJSON_Delete(value); ok=false; break; }
            }
            if(!end) break;
            *p=end;
        }
    }
    free(paths);
    if(!ok) { cJSON_Delete(sorted); return false; }
    return set_field(catalog,"folders",sorted);
}
bool ce_writing_article_set(CeWritingStore *s,const char *name,const CeArticleInfo *info) {
    if(!s || !s->ready) return false;
    if(!info) return fail(s,"Missing article properties");
    CeGroupGoal goal={info->goal,info->goal_unit,info->goal_mode,info->goal_deadline};
    if(!note_store_valid_name(name) || !memchr(info->folder,0,sizeof info->folder) ||
       !memchr(info->tags,0,sizeof info->tags) || !memchr(info->synopsis,0,sizeof info->synopsis) ||
       !valid_folder_path(info->folder) || !valid_label(info->tags,sizeof info->tags) ||
       !valid_synopsis(info->synopsis,sizeof info->synopsis) || info->status>2 || !goal_valid(&goal) ||
       info->order < -ORDER_LIMIT || info->order > ORDER_LIMIT)
        return fail(s,"Invalid article properties");
    cJSON *next=cJSON_Duplicate(s->catalog,true),*articles=next?cJSON_GetObjectItemCaseSensitive(next,"articles"):NULL;
    cJSON *item=articles?cJSON_GetObjectItemCaseSensitive(articles,name):NULL;
    if(!item && articles) item=cJSON_AddObjectToObject(articles,name);
    CeArticleInfo old={0};
    if(!article_decode(item,&old)) { cJSON_Delete(next); return fail(s,"Invalid original properties"); }
    /* Support both the simple word toggle and the multi-unit dashboard. */
    if(info->goal_unit==old.goal_unit && info->goal_words!=old.goal_words)
        goal.goal_unit=info->goal_words ? 1 : 0;
    bool changed_goal=goal.goal!=old.goal || goal.goal_unit!=old.goal_unit ||
        goal.goal_mode!=old.goal_mode || goal.goal_deadline!=old.goal_deadline;
    /* An absent or opaque legacy material field reads as ordinary writing.
     * An unrelated edit preserves its representation until the flag changes. */
    bool changed_material=cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item,"material"))!=info->material;
    if(!cJSON_IsObject(item) || !set_field(item,"folder",cJSON_CreateString(info->folder)) ||
       !set_field(item,"tags",cJSON_CreateString(info->tags)) || !set_field(item,"status",cJSON_CreateNumber(info->status)) ||
       (changed_goal && !set_goal(item,&goal,true)) || !set_field(item,"pinned",cJSON_CreateBool(info->pinned)) ||
       (strcmp(info->synopsis,old.synopsis) && !set_field(item,"synopsis",cJSON_CreateString(info->synopsis))) ||
       (changed_material && !set_field(item,"material",cJSON_CreateBool(info->material))) ||
       !set_field(item,"order",cJSON_CreateNumber(info->order)) || !ensure_folders(next,info->folder)) {
        cJSON_Delete(next); return fail(s,"Cannot prepare article properties; original preserved");
    }
    return save_catalog(s,next);
}
bool ce_writing_group_goal_get(CeWritingStore *s,const char *folder,CeWritingGroupGoal *out) {
    if(!s || !s->ready) return false;
    if(!out || !valid_folder_path(folder) ||
       ce_csl_unicode_validate(folder,strlen(folder),NULL)!=CE_CSL_UNICODE_OK)
        return fail(s,"写作目标的文件夹名无效");
    const cJSON *goals=cJSON_GetObjectItemCaseSensitive(s->catalog,"writingGoals");
    if(goals && !cJSON_IsObject(goals)) return fail(s,"无法识别已有的写作目标目录");
    const cJSON *entry=cJSON_GetObjectItemCaseSensitive(goals,folder);
    CeWritingGroupGoal result={0};
    if(entry) {
        const cJSON *target=cJSON_GetObjectItemCaseSensitive(entry,"target");
        const cJSON *unit=cJSON_GetObjectItemCaseSensitive(entry,"unit");
        if(!cJSON_IsObject(entry) || !integer(target,10000000) ||
           (unit && (!cJSON_IsString(unit) || (strcmp(unit->valuestring,"characters") && strcmp(unit->valuestring,"words")))))
            return fail(s,"无法识别此范围已有的写作目标");
        result.target=(size_t)target->valuedouble;
        result.words=result.target && unit && !strcmp(unit->valuestring,"words");
    }
    *out=result;
    return true;
}

static bool group_goal_has_extensions(const cJSON *entry) {
    const cJSON *member;
    cJSON_ArrayForEach(member,entry)
        if(strcmp(member->string,"target") && strcmp(member->string,"unit")) return true;
    return false;
}
bool ce_writing_group_goal_set(CeWritingStore *s,const char *folder,const CeWritingGroupGoal *goal) {
    if(!s || !s->ready) return false;
    if(!goal || goal->target>10000000) return fail(s,"写作目标须在 0 到 10000000 之间");
    CeWritingGroupGoal before;
    if(!ce_writing_group_goal_get(s,folder,&before)) return false;
    if(goal->target==before.target && (!goal->target || goal->words==before.words)) return true;
    cJSON *next=cJSON_Duplicate(s->catalog,true);
    cJSON *goals=cJSON_GetObjectItemCaseSensitive(next,"writingGoals");
    if(next && !goals) goals=cJSON_AddObjectToObject(next,"writingGoals");
    cJSON *entry=cJSON_GetObjectItemCaseSensitive(goals,folder);
    if(goals && !entry) entry=cJSON_AddObjectToObject(goals,folder);
    bool ok=entry!=NULL;
    if(ok && !goal->target && !group_goal_has_extensions(entry)) {
        cJSON_DeleteItemFromObjectCaseSensitive(goals,folder);
        if(!goals->child) cJSON_DeleteItemFromObjectCaseSensitive(next,"writingGoals");
    } else if(ok) {
        ok=set_field(entry,"target",cJSON_CreateNumber((double)goal->target));
        if(ok && goal->target) ok=set_field(entry,"unit",cJSON_CreateString(goal->words?"words":"characters"));
        else if(ok) cJSON_DeleteItemFromObjectCaseSensitive(entry,"unit");
    }
    if(!ok) { cJSON_Delete(next); return fail(s,"内存不足，无法保存写作目标"); }
    return save_catalog(s,next);
}

bool ce_writing_folder_add(CeWritingStore *s,const char *folder) {
    if(!s || !s->ready) return false;
    if(!valid_folder_path(folder) || !*folder) return fail(s,"Enter a valid folder path of up to eight levels");
    cJSON *next=cJSON_Duplicate(s->catalog,true);
    if(!next || !ensure_folders(next,folder)) { cJSON_Delete(next); return fail(s,"Cannot create folder"); }
    return save_catalog(s,next);
}
size_t ce_writing_folder_count(const CeWritingStore *s) { return s&&s->ready?(size_t)cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(s->catalog,"folders")):0; }
const char *ce_writing_folder_at(const CeWritingStore *s,size_t i) {
    cJSON *item=s&&s->ready&&i<=INT_MAX?cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(s->catalog,"folders"),(int)i):NULL;
    return cJSON_IsString(item)?item->valuestring:"";
}
bool ce_writing_dashboard_goal_get(const CeWritingStore *s,const char *folder,CeGroupGoal *out) {
    if(!s || !s->ready || !out || !valid_folder_path(folder) || !*folder) return false;
    const cJSON *goals=cJSON_GetObjectItemCaseSensitive(s->catalog,"groupGoals");
    return goal_decode(cJSON_GetObjectItemCaseSensitive(goals,folder),true,out);
}
bool ce_writing_dashboard_goal_set(CeWritingStore *s,const char *folder,const CeGroupGoal *goal) {
    if(!s || !s->ready) return false;
    if(!valid_folder_path(folder) || !*folder || !goal_valid(goal)) return fail(s,"Invalid group goal");
    cJSON *next=cJSON_Duplicate(s->catalog,true),*goals=cJSON_GetObjectItemCaseSensitive(next,"groupGoals");
    if(!goals && next) goals=cJSON_AddObjectToObject(next,"groupGoals");
    cJSON *item=cJSON_GetObjectItemCaseSensitive(goals,folder);
    if(!item && goals) item=cJSON_AddObjectToObject(goals,folder);
    if(!item || !set_goal(item,goal,false) || !ensure_folders(next,folder)) {
        cJSON_Delete(next); return fail(s,"Cannot prepare group goal");
    }
    return save_catalog(s,next);
}

typedef struct { const char *name; int32_t order; cJSON *item; } ArticlePosition;
static int compare_position_names(const void *left,const void *right) {
    return strcmp(((const ArticlePosition *)left)->name,((const ArticlePosition *)right)->name);
}
static bool prepare_order(CeWritingStore *s,const char *const *names,size_t count,
                          const char *sibling,const CeArticleInfo *parent,cJSON **out) {
    if(!names || count>ORDER_LIMIT) return fail(s,"Invalid article order");
    ArticlePosition *positions=malloc(count*sizeof *positions);
    if(!positions) return fail(s,"Cannot allocate article order");
    for(size_t i=0;i<count;i++) {
        if(!note_store_valid_name(names[i])) { free(positions); return fail(s,"Invalid article name"); }
        positions[i]=(ArticlePosition){names[i],(int32_t)(i+1),NULL};
    }
    qsort(positions,count,sizeof *positions,compare_position_names);
    for(size_t i=1;i<count;i++) if(!strcmp(positions[i-1].name,positions[i].name)) {
        free(positions); return fail(s,"Duplicate article in order");
    }
    if(sibling) {
        ArticlePosition key={.name=sibling};
        if(!bsearch(&key,positions,count,sizeof *positions,compare_position_names)) {
            free(positions); return fail(s,"Missing split sheet in article order");
        }
    }
    cJSON *next=cJSON_Duplicate(s->catalog,true),*articles=cJSON_GetObjectItemCaseSensitive(next,"articles"),*entry;
    cJSON_ArrayForEach(entry,articles) {
        ArticlePosition key={.name=entry->string};
        ArticlePosition *pos=bsearch(&key,positions,count,sizeof *positions,compare_position_names);
        if(pos) pos->item=entry;
    }
    bool ok=articles!=NULL;
    for(size_t i=0;ok && i<count;i++) {
        cJSON *item=positions[i].item;
        if(sibling && !strcmp(positions[i].name,sibling)) {
            /* A previously trashed name can still have a catalog row. Its
             * metadata belongs to the recovery record, not to the new sheet. */
            cJSON_DeleteItemFromObjectCaseSensitive(articles,sibling);
            item=cJSON_AddObjectToObject(articles,sibling);
            ok=item && cJSON_AddStringToObject(item,"folder",parent->folder) &&
                cJSON_AddStringToObject(item,"tags",parent->tags) && cJSON_AddNumberToObject(item,"status",parent->status) &&
                cJSON_AddBoolToObject(item,"material",parent->material) && cJSON_AddBoolToObject(item,"pinned",parent->pinned);
            if(!ok) break;
        }
        if(!item) item=cJSON_AddObjectToObject(articles,positions[i].name);
        ok=item && set_field(item,"order",cJSON_CreateNumber(positions[i].order));
    }
    free(positions);
    if(!ok) { cJSON_Delete(next); return fail(s,"Cannot prepare article order"); }
    *out=next; return true;
}
bool ce_writing_article_reorder(CeWritingStore *s,const char *const *names,size_t count) {
    if(!s || !s->ready) return false;
    cJSON *next=NULL;
    return !count || (prepare_order(s,names,count,NULL,NULL,&next) && save_catalog(s,next));
}
NoteResult ce_writing_create_sibling(CeWritingStore *s,NoteStore *notes,const char *name,
                                     const char *data,const CeArticleInfo *info,
                                     const char *const *order,size_t count) {
    if(!s || !s->ready || !notes || !data || !info || !count || !note_store_valid_name(name)) return NOTE_INVALID_NAME;
    cJSON *next=NULL;
    if(!prepare_order(s,order,count,name,info,&next)) return NOTE_IO_ERROR;
    char *bytes=catalog_valid(next)?prepare_json(s,next,CATALOG_LIMIT):NULL;
    if(!bytes) { cJSON_Delete(next); fail(s,"Cannot prepare split sheet catalog"); return NOTE_IO_ERROR; }
    NoteResult r=note_store_create(notes,name,data,strlen(data));
    if(r!=NOTE_OK) { cJSON_free(bytes); cJSON_Delete(next); fail(s,notes->error); return r; }
    if(commit_catalog(s,next,bytes)) return NOTE_OK;
    if(note_store_delete(notes,name)!=NOTE_OK)
        snprintf(s->error,sizeof s->error,"Catalog write and rollback failed for split copy %.180s",name);
    return NOTE_IO_ERROR;
}

static bool version_one(const cJSON *version) {
    return cJSON_IsNumber(version) && version->valuedouble==1;
}

/* Read a fresh tree for each transaction. A missing file is represented by a
 * NULL tree. NoteStore reads only change the handle's diagnostic buffer. */
static bool read_sidecar(const CeWritingStore *s,const char *name,size_t limit,cJSON **out) {
    NoteStore reader=s->catalog_store;
    char *bytes=NULL;
    size_t length=0;
    NoteResult result=note_store_read_bounded(&reader,name,limit,&bytes,&length);
    if(result==NOTE_NOT_FOUND) return true;
    bool ok=result==NOTE_OK && ce_csl_json_parse_strict_with_limit(bytes,length,limit,out,NULL,0);
    note_store_free(bytes);
    return ok;
}

static bool write_sidecar(CeWritingStore *s,const char *name,size_t limit,const cJSON *root) {
    char *bytes=prepare_json(s,root,limit);
    if(!bytes) return false;
    NoteResult result=note_store_write_atomic(&s->catalog_store,name,bytes,strlen(bytes));
    cJSON_free(bytes);
    if(result!=NOTE_OK) return fail(s,s->catalog_store.error);
    s->error[0]=0;
    return true;
}

CeWritingPrefs ce_writing_prefs_default(void) {
    return (CeWritingPrefs){.font_size=18,.line_height_pct=155,.column_width=720,
                            .theme=CE_PAPER_THEME_WARM,.inline_markdown=true,
                            .focus_scope=CE_FOCUS_SCOPE_OFF,.smart_typography=true};
}

static bool prefs_valid(const CeWritingPrefs *p) {
    return p && p->font_size>=14 && p->font_size<=26 && p->line_height_pct>=130 &&
        p->line_height_pct<=200 && p->column_width>=560 && p->column_width<=920 &&
        p->theme<=CE_PAPER_THEME_MIDNIGHT && p->export_style<=CE_EXPORT_STYLE_PRINT &&
        (unsigned)p->focus_scope<=CE_FOCUS_SCOPE_LINE &&
        memchr(p->custom_style,0,sizeof p->custom_style) &&
        (!*p->custom_style || ce_publish_style_valid_stem(p->custom_style,strlen(p->custom_style)));
}

static bool optional_unsigned(const cJSON *root,const char *key,unsigned *field) {
    const cJSON *value=cJSON_GetObjectItemCaseSensitive(root,key);
    if(!value) return true;
    if(!integer(value,UINT_MAX)) return false;
    *field=(unsigned)value->valuedouble;
    return true;
}

static size_t tag_separator(const char *p) {
    if(*p==',' || *p==';') return 1;
    return !strncmp(p,"，",3) || !strncmp(p,"、",3) || !strncmp(p,"；",3) ? 3 : 0;
}
bool ce_writing_next_tag(const char **cursor,WritingTag *tag) {
    while(*cursor && **cursor) {
        const char *start=*cursor,*end=start;
        size_t separator=0;
        while(*end && !(separator=tag_separator(end))) ++end;
        *cursor=end+separator;
        while(start<end && *start==' ') ++start;
        while(end>start && end[-1]==' ') --end;
        if(end>start) { *tag=(WritingTag){start,(size_t)(end-start)}; return true; }
    }
    return false;
}
static bool normalized_tag(const char **cursor,WritingTag *tag) {
    while(ce_writing_next_tag(cursor,tag)) {
        while(tag->length && (*tag->text=='#' || *tag->text==' ')) { ++tag->text; --tag->length; }
        if(tag->length) return true;
    }
    return false;
}
static unsigned char fold_ascii(unsigned char c) {
    return c>='A' && c<='Z' ? (unsigned char)(c+('a'-'A')) : c;
}
static bool equal_folded(const char *left,const char *right,size_t length) {
    for(size_t i=0;i<length;i++) if(fold_ascii((unsigned char)left[i])!=fold_ascii((unsigned char)right[i])) return false;
    return true;
}
static bool has_tag(const char *article,WritingTag wanted) {
    WritingTag tag;
    while(normalized_tag(&article,&tag))
        if(tag.length==wanted.length && equal_folded(tag.text,wanted.text,tag.length)) return true;
    return false;
}
bool ce_writing_tags_match(const char *article_tags,const char *include_tags,const char *exclude_tags) {
    WritingTag tag;
    while(normalized_tag(&exclude_tags,&tag)) if(has_tag(article_tags,tag)) return false;
    while(normalized_tag(&include_tags,&tag)) if(!has_tag(article_tags,tag)) return false;
    return true;
}
static bool contains_keyword(const char *text,const char *keyword,size_t length) {
    size_t n=strlen(text);
    for(size_t i=0;i+length<=n;i++) if(equal_folded(text+i,keyword,length)) return true;
    return false;
}
bool ce_writing_filter_matches(const CeSmartFilter *f,const char *filename,const CeArticleInfo *info) {
    if(!f || !filename || !info || f->status>3 || f->material_mode>CE_MATERIAL_ONLY ||
       (f->status && info->status!=f->status-1) || (f->material_mode==CE_MATERIAL_ONLY && !info->material) ||
       (f->material_mode==CE_MATERIAL_EXCLUDE && info->material) || !ce_writing_folder_matches(info->folder,f->folder) ||
       !ce_writing_tags_match(info->tags,f->include_tags,f->exclude_tags)) return false;
    size_t length=strlen(f->keyword);
    return !length || contains_keyword(filename,f->keyword,length) || contains_keyword(info->folder,f->keyword,length) ||
        contains_keyword(info->tags,f->keyword,length) || contains_keyword(info->synopsis,f->keyword,length);
}

static bool filter_text(const cJSON *item,const char *key,char *out,size_t capacity) {
    const cJSON *value=cJSON_GetObjectItemCaseSensitive(item,key);
    if(!value) return true;
    if(!cJSON_IsString(value) || !valid_label(value->valuestring,capacity)) return false;
    memcpy(out,value->valuestring,strlen(value->valuestring)+1);
    return true;
}
static bool smart_filter_decode(const cJSON *item,CeSmartFilter *out) {
    CeSmartFilter f={0};
    if(!cJSON_IsObject(item) || !filter_text(item,"name",f.name,sizeof f.name) || !*f.name ||
       !filter_text(item,"folder",f.folder,sizeof f.folder) || !valid_folder_path(f.folder) ||
       !filter_text(item,"includeTags",f.include_tags,sizeof f.include_tags) ||
       !filter_text(item,"excludeTags",f.exclude_tags,sizeof f.exclude_tags) ||
       !filter_text(item,"keyword",f.keyword,sizeof f.keyword) ||
       !optional_unsigned(item,"status",&f.status) || f.status>3 ||
       !optional_unsigned(item,"materialMode",&f.material_mode) || f.material_mode>CE_MATERIAL_ONLY) return false;
    if(out) *out=f;
    return true;
}
static int compare_strings(const void *left,const void *right) {
    return strcmp(*(const char *const *)left,*(const char *const *)right);
}
static bool filters_valid(const cJSON *root) {
    const cJSON *filters=cJSON_GetObjectItemCaseSensitive(root,"filters"),*entry;
    if(!cJSON_IsObject(root) || !version_one(cJSON_GetObjectItemCaseSensitive(root,"version")) || !cJSON_IsArray(filters)) return false;
    size_t count=(size_t)cJSON_GetArraySize(filters),i=0;
    const char **names=count>1?malloc(count*sizeof *names):NULL;
    if(count>1 && !names) return false;
    bool ok=true;
    cJSON_ArrayForEach(entry,filters) {
        if(!smart_filter_decode(entry,NULL)) { ok=false; break; }
        if(names) names[i++]=str(entry,"name");
    }
    if(ok && names) {
        qsort(names,count,sizeof *names,compare_strings);
        for(i=1;i<count;i++) if(!strcmp(names[i-1],names[i])) { ok=false; break; }
    }
    free(names);
    return ok;
}
static bool read_filters(const CeWritingStore *s,cJSON **root) {
    return s && s->ready && read_sidecar(s,"filters.json",FILTERS_LIMIT,root) && (!*root || filters_valid(*root));
}
bool ce_writing_filter_list(const CeWritingStore *s,CeSmartFilter **out,size_t *count) {
    cJSON *root=NULL;
    if(!count || !read_filters(s,&root)) { cJSON_Delete(root); return false; }
    const cJSON *array=cJSON_GetObjectItemCaseSensitive(root,"filters"),*item;
    size_t n=(size_t)cJSON_GetArraySize(array),i=0;
    if(out) {
        CeSmartFilter *list=n?malloc(n*sizeof *list):NULL;
        if(n && !list) { cJSON_Delete(root); return false; }
        cJSON_ArrayForEach(item,array) smart_filter_decode(item,&list[i++]);
        *out=list;
    }
    cJSON_Delete(root); *count=n; return true;
}
size_t ce_writing_filter_count(const CeWritingStore *s) {
    size_t count=0;
    ce_writing_filter_list(s,NULL,&count); return count;
}
bool ce_writing_filter_get(const CeWritingStore *s,size_t index,CeSmartFilter *out) {
    cJSON *root=NULL;
    bool ok=out && index<=INT_MAX && read_filters(s,&root) &&
        smart_filter_decode(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(root,"filters"),(int)index),out);
    cJSON_Delete(root); return ok;
}
static cJSON *find_filter(cJSON *array,const char *name) {
    cJSON *item;
    cJSON_ArrayForEach(item,array) if(!strcmp(str(item,"name"),name)) return item;
    return NULL;
}
static bool bounded_label(const char *text,size_t capacity) {
    return memchr(text,0,capacity) && valid_label(text,capacity);
}
static bool smart_filter_valid(const CeSmartFilter *f) {
    if(!f || !bounded_label(f->name,sizeof f->name) || !*f->name || !memchr(f->folder,0,sizeof f->folder) ||
       !valid_folder_path(f->folder) || !bounded_label(f->include_tags,sizeof f->include_tags) ||
       !bounded_label(f->exclude_tags,sizeof f->exclude_tags) || !bounded_label(f->keyword,sizeof f->keyword) ||
       f->status>3 || f->material_mode>CE_MATERIAL_ONLY) return false;
    return true;
}
static bool set_smart_filter(cJSON *item,const CeSmartFilter *f) {
    return item && set_field(item,"name",cJSON_CreateString(f->name)) && set_field(item,"folder",cJSON_CreateString(f->folder)) &&
        set_field(item,"includeTags",cJSON_CreateString(f->include_tags)) && set_field(item,"excludeTags",cJSON_CreateString(f->exclude_tags)) &&
        set_field(item,"status",cJSON_CreateNumber(f->status)) && set_field(item,"materialMode",cJSON_CreateNumber(f->material_mode)) &&
        set_field(item,"keyword",cJSON_CreateString(f->keyword));
}
#include "writing_store_filters.inc"

bool ce_writing_smart_filter_save(CeWritingStore *s,const CeSmartFilter *f) {
    if(!s || !s->ready) return false;
    if(!smart_filter_valid(f)) return fail(s,"Invalid smart filter");
    cJSON *root=NULL;
    if(!read_filters(s,&root)) { cJSON_Delete(root); return fail(s,"Invalid smart filters file; original preserved"); }
    cJSON *array=NULL;
    if(root) array=cJSON_GetObjectItemCaseSensitive(root,"filters");
    else {
        root=cJSON_CreateObject();
        if(root && cJSON_AddNumberToObject(root,"version",1)) array=cJSON_AddArrayToObject(root,"filters");
    }
    cJSON *item=find_filter(array,f->name);
    if(!item && array) {
        item=cJSON_CreateObject();
        if(!item || !cJSON_AddItemToArray(array,item)) { cJSON_Delete(item); item=NULL; }
    }
    bool ok=set_smart_filter(item,f) && filters_valid(root);
    if(ok) ok=write_sidecar(s,"filters.json",FILTERS_LIMIT,root);
    else fail(s,"Cannot prepare smart filter");
    cJSON_Delete(root); return ok;
}
bool ce_writing_filter_delete(CeWritingStore *s,const char *name) {
    if(!s || !s->ready) return false;
    if(!valid_label(name,sizeof ((CeSmartFilter *)0)->name) || !*name) return fail(s,"Invalid smart filter name");
    cJSON *root=NULL;
    if(!read_filters(s,&root)) { cJSON_Delete(root); return fail(s,"Invalid smart filters file; original preserved"); }
    cJSON *array=cJSON_GetObjectItemCaseSensitive(root,"filters"),*item=find_filter(array,name);
    if(!item) { cJSON_Delete(root); return fail(s,"Smart filter not found"); }
    cJSON_Delete(cJSON_DetachItemViaPointer(array,item));
    bool ok=write_sidecar(s,"filters.json",FILTERS_LIMIT,root);
    cJSON_Delete(root); return ok;
}

static bool prefs_decode(const cJSON *root,CeWritingPrefs *out) {
    CeWritingPrefs p=ce_writing_prefs_default();
    const cJSON *version=cJSON_GetObjectItemCaseSensitive(root,"version");
    const cJSON *markdown=cJSON_GetObjectItemCaseSensitive(root,"inlineMarkdown");
    const cJSON *scope=cJSON_GetObjectItemCaseSensitive(root,"focusScope");
    const cJSON *smart=cJSON_GetObjectItemCaseSensitive(root,"smartTypography");
    const cJSON *custom=cJSON_GetObjectItemCaseSensitive(root,"customStyle");
    if(custom) {
        if(!cJSON_IsString(custom) || strlen(custom->valuestring)>=sizeof p.custom_style) return false;
        memcpy(p.custom_style,custom->valuestring,strlen(custom->valuestring)+1);
    }
    if(!cJSON_IsObject(root) || (version && !version_one(version)) || (markdown && !cJSON_IsBool(markdown)) ||
       (scope && !integer(scope,CE_FOCUS_SCOPE_LINE)) || (smart && !cJSON_IsBool(smart)) ||
       !optional_unsigned(root,"fontSize",&p.font_size) || !optional_unsigned(root,"lineHeightPct",&p.line_height_pct) ||
       !optional_unsigned(root,"columnWidth",&p.column_width) || !optional_unsigned(root,"theme",&p.theme) ||
       !optional_unsigned(root,"exportStyle",&p.export_style) || !prefs_valid(&p))
        return false;
    if(markdown) p.inline_markdown=cJSON_IsTrue(markdown);
    if(scope) p.focus_scope=(CeFocusScope)scope->valueint;
    if(smart) p.smart_typography=cJSON_IsTrue(smart);
    if(out) *out=p;
    return true;
}

bool ce_writing_prefs_get(const CeWritingStore *s,CeWritingPrefs *out) {
    cJSON *root=NULL;
    if(!s || !s->ready || !out || !read_sidecar(s,"preferences.json",PREFS_LIMIT,&root)) return false;
    bool ok=!root || prefs_decode(root,out);
    if(!root) *out=ce_writing_prefs_default();
    cJSON_Delete(root);
    return ok;
}

bool ce_writing_prefs_set(CeWritingStore *s,const CeWritingPrefs *p) {
    if(!s || !s->ready) return false;
    if(!prefs_valid(p)) return fail(s,"Invalid writing preferences");
    cJSON *root=NULL;
    if(!read_sidecar(s,"preferences.json",PREFS_LIMIT,&root) || (root && !prefs_decode(root,NULL))) {
        cJSON_Delete(root); return fail(s,"Invalid preferences file; original preserved");
    }
    if(!root) root=cJSON_CreateObject();
    bool ok=root && set_field(root,"version",cJSON_CreateNumber(1)) &&
        set_field(root,"fontSize",cJSON_CreateNumber(p->font_size)) &&
        set_field(root,"lineHeightPct",cJSON_CreateNumber(p->line_height_pct)) &&
        set_field(root,"columnWidth",cJSON_CreateNumber(p->column_width)) &&
        set_field(root,"theme",cJSON_CreateNumber(p->theme)) &&
        set_field(root,"exportStyle",cJSON_CreateNumber(p->export_style)) &&
        set_field(root,"customStyle",cJSON_CreateString(p->custom_style)) &&
        set_field(root,"inlineMarkdown",cJSON_CreateBool(p->inline_markdown)) &&
        set_field(root,"focusScope",cJSON_CreateNumber(p->focus_scope)) &&
        set_field(root,"smartTypography",cJSON_CreateBool(p->smart_typography));
    if(ok) ok=write_sidecar(s,"preferences.json",PREFS_LIMIT,root);
    else fail(s,"Cannot prepare writing preferences");
    cJSON_Delete(root);
    return ok;
}

/* Zero-based proleptic Gregorian ordinal. The four-digit civil date format
 * covers years 0001..9999, including dates before the Unix epoch. */
static int year_start(int year) {
    int y=year-1;
    return 365*y+y/4-y/100+y/400;
}
static int month_length(int year,int month) {
    static const int lengths[]={31,28,31,30,31,30,31,31,30,31,30,31};
    return lengths[month-1]+(month==2 && year%4==0 && (year%100!=0 || year%400==0));
}
static bool utc_ordinal(int64_t seconds,int *ordinal) {
    int64_t day=writing_utc_day(seconds)+year_start(1970);
    if(day<0 || day>=year_start(10000)) return false;
    *ordinal=(int)day;
    return true;
}
static void format_date(int ordinal,char date[16]) {
    if(ordinal<0 || ordinal>=year_start(10000)) { *date=0; return; }
    int year=1,limit=10000;
    while(limit-year>1) {
        int mid=(year+limit)/2;
        if(year_start(mid)<=ordinal) year=mid;
        else limit=mid;
    }
    int day=ordinal-year_start(year)+1,month=1;
    while(day>month_length(year,month)) { day-=month_length(year,month); ++month; }
    snprintf(date,16,"%04d-%02d-%02d",year,month,day);
}
static bool parse_date(const char *date,int *ordinal) {
    if(!date || strlen(date)!=10 || date[4]!='-' || date[7]!='-') return false;
    for(unsigned i=0;i<10;i++)
        if(i!=4 && i!=7 && (date[i]<'0' || date[i]>'9')) return false;
    int year=atoi(date),month=atoi(date+5),day=atoi(date+8);
    if(!year || month<1 || month>12 || day<1 || day>month_length(year,month)) return false;
    *ordinal=year_start(year)+day-1;
    for(int m=1;m<month;m++) *ordinal+=month_length(year,m);
    return true;
}

bool ce_writing_deadline_parse(const char *date,int64_t *out) {
    if(!date || !out) return false;
    if(!*date) { *out=0; return true; }
    int day;
    if(!parse_date(date,&day) || day<year_start(1970)) return false;
    int64_t seconds=(int64_t)(day-year_start(1970))*86400;
    *out=seconds ? seconds : 1; /* Zero is reserved for no deadline. */
    return true;
}
bool ce_writing_deadline_format(int64_t seconds,char date[16]) {
    int day;
    if(!date || seconds<0 || !utc_ordinal(seconds,&day)) return false;
    if(seconds) format_date(day,date); else date[0]=0;
    return true;
}
bool ce_writing_utc_timestamp(int64_t seconds,char out[21]) {
    int day;
    if(!out || !utc_ordinal(seconds,&day)) return false;
    char date[16]; format_date(day,date);
    int elapsed=(int)(seconds%86400);
    if(elapsed<0) elapsed+=86400;
    return snprintf(out,21,"%sT%02d:%02d:%02dZ",date,elapsed/3600,elapsed/60%60,elapsed%60)==20;
}

/* Each on-disk count must fit both the host size_t and an exact JSON integer. */
static size_t count_limit(void) {
    return (size_t)(SIZE_MAX < (uint64_t)MAX_TIMESTAMP ? SIZE_MAX : MAX_TIMESTAMP);
}
static bool read_day(const cJSON *item,CeWritingDay *day,int *ordinal) {
    const cJSON *chars=cJSON_GetObjectItemCaseSensitive(item,"chars"),*words=cJSON_GetObjectItemCaseSensitive(item,"words"),
        *sessions=cJSON_GetObjectItemCaseSensitive(item,"sessions");
    if(!cJSON_IsObject(item) || !parse_date(item->string,ordinal) || !integer(chars,(double)count_limit()) ||
       !integer(words,(double)count_limit()) || !integer(sessions,UINT_MAX)) return false;
    memcpy(day->date,item->string,11); /* parse_date checked ten bytes plus NUL. */
    day->chars=(size_t)chars->valuedouble; day->words=(size_t)words->valuedouble;
    day->sessions=(unsigned)sessions->valuedouble;
    return true;
}
static int compare_days(const void *left,const void *right) {
    return *(const int *)left-*(const int *)right;
}
static bool history_decode(const cJSON *root,int today,CeWritingHistorySummary *summary) {
    const cJSON *days=cJSON_GetObjectItemCaseSensitive(root,"days");
    if(!cJSON_IsObject(root) || !version_one(cJSON_GetObjectItemCaseSensitive(root,"version")) || !cJSON_IsObject(days)) return false;
    size_t count=(size_t)cJSON_GetArraySize(days),written=0;
    int *active=summary && count ? malloc(count*sizeof *active) : NULL;
    if(summary && count && !active) return false;
    const cJSON *item;
    bool ok=true;
    cJSON_ArrayForEach(item,days) {
        CeWritingDay day={0}; int ordinal;
        if(!read_day(item,&day,&ordinal)) { ok=false; break; }
        if(!summary) continue;
        if(day.chars || day.words) active[written++]=ordinal;
        int index=ordinal-(today-6);
        if(index<0 || index>=7) continue;
        if(day.chars>SIZE_MAX-summary->week_chars || day.words>SIZE_MAX-summary->week_words) { ok=false; break; }
        summary->recent[index]=day;
        summary->week_chars+=day.chars; summary->week_words+=day.words;
    }
    if(ok && written) {
        qsort(active,written,sizeof *active,compare_days);
        unsigned run=0;
        for(size_t i=0;i<written;i++) {
            run=i && active[i]==active[i-1]+1 ? run+1 : 1;
            if(run>summary->best_streak) summary->best_streak=run;
            if(active[i]==today || active[i]==today-1) summary->current_streak=run;
        }
    }
    free(active);
    return ok;
}

bool ce_writing_session_record(CeWritingStore *s,int64_t now_utc,size_t added_chars,size_t added_words) {
    if(!s || !s->ready) return false;
    if(!added_chars && !added_words) return true;
    int ordinal;
    if(!utc_ordinal(now_utc,&ordinal)) return fail(s,"Session date is outside the calendar range");
    cJSON *root=NULL;
    if(!read_sidecar(s,"sessions.json",SESSIONS_LIMIT,&root) || (root && !history_decode(root,0,NULL))) {
        cJSON_Delete(root); return fail(s,"Invalid writing history; original preserved");
    }
    cJSON *days=NULL;
    if(root) days=cJSON_GetObjectItemCaseSensitive(root,"days");
    else {
        root=cJSON_CreateObject();
        if(root && cJSON_AddNumberToObject(root,"version",1)) days=cJSON_AddObjectToObject(root,"days");
    }
    CeWritingDay day={0};
    format_date(ordinal,day.date);
    cJSON *entry=cJSON_GetObjectItemCaseSensitive(days,day.date);
    if(entry) read_day(entry,&day,&ordinal); /* Validated above. */
    else if(days) entry=cJSON_AddObjectToObject(days,day.date);
    if(added_chars>count_limit()-day.chars || added_words>count_limit()-day.words || day.sessions==UINT_MAX) {
        cJSON_Delete(root); return fail(s,"Daily writing count exceeds the storage range");
    }
    bool ok=entry && set_field(entry,"chars",cJSON_CreateNumber((double)(day.chars+added_chars))) &&
        set_field(entry,"words",cJSON_CreateNumber((double)(day.words+added_words))) &&
        set_field(entry,"sessions",cJSON_CreateNumber(day.sessions+1));
    if(ok) ok=write_sidecar(s,"sessions.json",SESSIONS_LIMIT,root);
    else fail(s,"Cannot prepare writing history");
    cJSON_Delete(root);
    return ok;
}

bool ce_writing_session_summary(const CeWritingStore *s,int64_t now_utc,CeWritingHistorySummary *out) {
    int today;
    if(!s || !s->ready || !out || !utc_ordinal(now_utc,&today) || today<6) return false;
    CeWritingHistorySummary summary={0};
    summary.recent_count=7;
    for(int i=0;i<7;i++) format_date(today-6+i,summary.recent[i].date);
    cJSON *root=NULL;
    bool ok=read_sidecar(s,"sessions.json",SESSIONS_LIMIT,&root) && (!root || history_decode(root,today,&summary));
    cJSON_Delete(root);
    if(!ok) return false;
    summary.today_chars=summary.recent[6].chars;
    summary.today_words=summary.recent[6].words;
    *out=summary;
    return true;
}

/* A backup can move between filesystems with different case rules. */
static bool ascii_prefix(const char *text,const char *lowercase) {
    while(*lowercase) {
        unsigned char c=(unsigned char)*text++;
        if(c>='A' && c<='Z') c=(unsigned char)(c+('a'-'A'));
        if(c!=(unsigned char)*lowercase++) return false;
    }
    return true;
}

bool ce_writing_validate_sidecar(const char *relative,const char *bytes,size_t size,char *error,size_t capacity) {
    static const char styles[]=".notelab-writing/styles/";
    if(ascii_prefix(relative,styles)) {
        const char *file=relative+sizeof styles-1,*ext=strrchr(file,'.');
        if(ext && ascii_prefix(ext,".css") && !ext[4]) {
            if(!ce_publish_style_valid_stem(file,(size_t)(ext-file))) {
                if(error && capacity) snprintf(error,capacity,"Invalid stylesheet name in %s",relative);
                return false;
            }
            char reason[128];
            if(ce_publish_style_validate_css(bytes,size,reason,sizeof reason)) return true;
            if(error && capacity) snprintf(error,capacity,"%s: %s",relative,reason);
            return false;
        }
    }
    size_t limit;
    if(!strcmp(relative,".notelab-writing/catalog.json")) limit=CATALOG_LIMIT;
    else if(!strcmp(relative,".notelab-writing/sessions.json")) limit=SESSIONS_LIMIT;
    else if(!strcmp(relative,".notelab-writing/preferences.json")) limit=PREFS_LIMIT;
    else if(!strcmp(relative,".notelab-writing/filters.json")) limit=FILTERS_LIMIT;
    else return true;
    cJSON *root=NULL;
    if(!ce_csl_json_parse_strict_with_limit(bytes,size,limit,&root,error,capacity)) return false;
    bool ok;
    if(limit==CATALOG_LIMIT) ok=catalog_valid(root);
    else if(limit==SESSIONS_LIMIT) ok=history_decode(root,0,NULL);
    else if(limit==FILTERS_LIMIT) ok=filters_valid(root);
    else ok=prefs_decode(root,NULL);
    cJSON_Delete(root);
    if(!ok && error && capacity) snprintf(error,capacity,"Invalid writing data in %s",relative);
    return ok;
}
static cJSON *archive_load(CeWritingStore *s,bool trash,const char *id) {
    NoteStore *files=trash?&s->trash:&s->versions; char *bytes=NULL; size_t length=0;
    if(note_store_read_bounded(files,id,ARCHIVE_LIMIT,&bytes,&length)!=NOTE_OK) { fail(s,files->error); return NULL; }
    cJSON *record=NULL;
    bool decoded=ce_csl_json_parse_strict_with_limit(bytes,length,ARCHIVE_LIMIT,&record,s->error,sizeof s->error);
    note_store_free(bytes);
    if(!decoded) return NULL;
    const char *name=record?str(record,"name"):NULL,*data=record?str(record,"data"):NULL;
    cJSON *stamp=record?cJSON_GetObjectItemCaseSensitive(record,"time"):NULL;
    cJSON *article=record?cJSON_GetObjectItemCaseSensitive(record,"article"):NULL;
    if(!cJSON_IsObject(record) || !name || !data || strlen(data)>ARTICLE_LIMIT || !note_store_valid_name(name) ||
       !integer(stamp,(double)MAX_TIMESTAMP) || (article && !article_decode(article,NULL))) {
        cJSON_Delete(record); fail(s,"Recovery record is invalid; preserved unchanged"); return NULL;
    }
    return record;
}
void ce_writing_archive_list_free(CeArchiveList *list) {
    if(!list) return;
    for(size_t i=0;i<list->count;i++) { free(list->entries[i].id); free(list->entries[i].name); }
    free(list->entries); memset(list,0,sizeof *list);
}
static int newer(const void *a,const void *b) {
    const CeArchiveEntry *x=a,*y=b;
    if(x->timestamp!=y->timestamp) return x->timestamp<y->timestamp?1:-1;
    return strcmp(y->id,x->id);
}
bool ce_writing_archive_list(CeWritingStore *s,bool trash,const char *name,CeArchiveList *out) {
    if(!s || !s->ready || !out) return false;
    NoteStore *files=trash?&s->trash:&s->versions; NoteList names={0}; CeArchiveList next={0};
    if(note_store_list(files,&names)!=NOTE_OK) return fail(s,files->error);
    next.entries=calloc(names.count?names.count:1,sizeof *next.entries);
    bool ok=next.entries!=NULL;
    for(size_t i=0;ok && i<names.count;i++) {
        cJSON *record=archive_load(s,trash,names.names[i]);
        if(!record) { ok=false; break; }
        const char *owner=str(record,"name");
        if(!name || !strcmp(name,owner)) {
            CeArchiveEntry *entry=&next.entries[next.count++];
            entry->id=duplicate(names.names[i]); entry->name=duplicate(owner);
            entry->timestamp=(int64_t)cJSON_GetObjectItemCaseSensitive(record,"time")->valuedouble;
            ok=entry->id && entry->name;
        }
        cJSON_Delete(record);
    }
    note_store_list_free(&names);
    if(!ok) { ce_writing_archive_list_free(&next); return fail(s,"Cannot list recovery records; original files preserved"); }
    qsort(next.entries,next.count,sizeof *next.entries,newer);
    ce_writing_archive_list_free(out); *out=next; return true;
}
bool ce_writing_archive_read(CeWritingStore *s,bool trash,const char *id,char **name,char **data) {
    if(!s || !s->ready || !name || !data) return false;
    cJSON *record=archive_load(s,trash,id); if(!record) return false;
    char *n=duplicate(str(record,"name")),*d=duplicate(str(record,"data")); cJSON_Delete(record);
    if(!n || !d) { free(n); free(d); return fail(s,"Out of memory; recovery unchanged"); }
    *name=n; *data=d; return true;
}
static bool archive_write(CeWritingStore *s,bool trash,const char *name,const char *data,int64_t now) {
    if(!note_store_valid_name(name) || !data || strlen(data)>ARTICLE_LIMIT || now<0 || now>MAX_TIMESTAMP) return fail(s,"Invalid recovery data");
    cJSON *record=cJSON_CreateObject();
    if(!record || !cJSON_AddStringToObject(record,"name",name) || !cJSON_AddStringToObject(record,"data",data) || !cJSON_AddNumberToObject(record,"time",(double)now)) { cJSON_Delete(record); return fail(s,"Out of memory; original preserved"); }
    cJSON *meta=cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(s->catalog,"articles"),name);
    if(meta && (!article_decode(meta,NULL) || !set_field(record,"article",cJSON_Duplicate(meta,true)))) { cJSON_Delete(record); return fail(s,"Cannot preserve article properties"); }
    char *bytes=prepare_json(s,record,ARCHIVE_LIMIT); cJSON_Delete(record);
    if(!bytes) return false;
    NoteStore *files=trash?&s->trash:&s->versions; NoteResult result=NOTE_EXISTS;
    for(unsigned attempt=0;attempt<10000 && result==NOTE_EXISTS;attempt++) {
        char id[80]; snprintf(id,sizeof id,"%s-%020lld-%010u.json",trash?"trash":"version",(long long)now,++s->sequence);
        result=note_store_create(files,id,bytes,strlen(bytes));
    }
    cJSON_free(bytes); return result==NOTE_OK?true:fail(s,files->error);
}
bool ce_writing_snapshot(CeWritingStore *s,const char *name,const char *data,int64_t now) {
    if(!s || !s->ready) return false;
    if(!note_store_valid_name(name) || !data || strlen(data)>ARTICLE_LIMIT || now<0 || now>MAX_TIMESTAMP) return fail(s,"Invalid recovery data");
    CeArchiveList list={0}; if(!ce_writing_archive_list(s,false,name,&list)) return false;
    if(list.count) {
        char *owner=NULL,*previous=NULL;
        bool ok=ce_writing_archive_read(s,false,list.entries[0].id,&owner,&previous);
        if(!ok) { ce_writing_archive_list_free(&list); return false; }
        bool same=!strcmp(previous,data); free(owner); free(previous);
        if(same) { ce_writing_archive_list_free(&list); return true; }
    }
    ce_writing_archive_list_free(&list); return archive_write(s,false,name,data,now);
}
bool ce_writing_trash_note(CeWritingStore *s,NoteStore *notes,const char *name,int64_t now) {
    if(!s || !s->ready) return false;
    char *data=NULL; size_t length=0;
    if(note_store_read_bounded(notes,name,ARTICLE_LIMIT,&data,&length)!=NOTE_OK) return fail(s,notes->error);
    bool ok=memchr(data,0,length)?fail(s,"Binary NUL data cannot be archived; original preserved"):archive_write(s,true,name,data,now); note_store_free(data);
    if(!ok) return false;
    if(note_store_delete(notes,name)!=NOTE_OK) return fail(s,notes->error);
    return true;
}
/* Prepare the catalogue first, then create the file exclusively. Retain the
 * original store and roll back only our new file if the catalogue write fails. */
static bool create_with_properties(CeWritingStore *s,NoteStore *notes,const char *name,const char *data,
                                   const cJSON *meta) {
    cJSON *next=cJSON_Duplicate(s->catalog,true);
    cJSON *articles=cJSON_GetObjectItemCaseSensitive(next,"articles");
    bool prepared=articles!=NULL;
    if(prepared && meta) {
        prepared=set_field(articles,name,cJSON_Duplicate(meta,true));
        const char *folder=str(meta,"folder");
        if(prepared && folder) prepared=ensure_folders(next,folder);
    } else if(prepared) cJSON_DeleteItemFromObjectCaseSensitive(articles,name);
    char *bytes=prepared && catalog_valid(next)?prepare_json(s,next,CATALOG_LIMIT):NULL;
    if(!bytes) { cJSON_Delete(next); return fail(s,"无法准备新文章属性，尚未创建文件"); }
    if(note_store_create(notes,name,data,strlen(data))!=NOTE_OK) {
        cJSON_free(bytes); cJSON_Delete(next); return fail(s,notes->error);
    }
    if(commit_catalog(s,next,bytes)) return true;
    if(note_store_delete(notes,name)!=NOTE_OK)
        return fail(s,"文章属性保存失败，新建的文章文件无法撤回。请检查文章库。");
    return false;
}

bool ce_writing_create_excerpt(CeWritingStore *s,NoteStore *notes,const char *source,const char *name,const char *json) {
    if(!s || !s->ready) return false;
    if(!notes || !note_store_valid_name(source) || !note_store_valid_json_name(name) || !json || !*json || strlen(json)>ARTICLE_LIMIT)
        return fail(s,"摘录文件名无效或文稿超出大小限制");
    CeArticleInfo info;
    if(!ce_writing_article_get(s,source,&info)) return false;
    cJSON *meta=NULL;
    if(*info.folder || *info.tags || info.material) {
        meta=cJSON_CreateObject();
        if(!meta || (*info.folder && !cJSON_AddStringToObject(meta,"folder",info.folder)) ||
           (*info.tags && !cJSON_AddStringToObject(meta,"tags",info.tags)) ||
           (info.material && !cJSON_AddTrueToObject(meta,"material"))) {
            cJSON_Delete(meta); return fail(s,"无法准备摘录的文章属性");
        }
    } else if(!cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(s->catalog,"articles"),name)) {
        return note_store_create(notes,name,json,strlen(json))==NOTE_OK || fail(s,notes->error);
    }
    bool ok=create_with_properties(s,notes,name,json,meta);
    cJSON_Delete(meta);
    return ok;
}

bool ce_writing_trash_restore(CeWritingStore *s,NoteStore *notes,const char *id,const char *new_name) {
    if(!s || !s->ready) return false;
    if(!notes) return fail(s,"Cannot open note storage for recovery");
    cJSON *record=archive_load(s,true,id);
    if(!record) return false;
    const char *name=new_name?new_name:str(record,"name");
    bool ok=note_store_valid_name(name)?
        create_with_properties(s,notes,name,str(record,"data"),cJSON_GetObjectItemCaseSensitive(record,"article")):
        fail(s,"Invalid restore name; recovery retained");
    cJSON_Delete(record);
    return ok;
}
