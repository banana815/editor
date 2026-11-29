#include "writing_store.h"
#include "writing_internal.h"
#include "cJSON.h"
#include "csl_json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <limits.h>

#define ARTICLE_LIMIT (16u*1024u*1024u)
#define CATALOG_LIMIT (16u*1024u*1024u)
#define SESSIONS_LIMIT (1024u*1024u)
#define PREFS_LIMIT (64u*1024u)
/* A 16 MiB article may need six bytes per escaped control character. Metadata
 * is an object, not another escaped string. Readers and writers share this cap. */
#define ARCHIVE_LIMIT (6u*ARTICLE_LIMIT+CATALOG_LIMIT+1024u*1024u)
#define MAX_TIMESTAMP INT64_C(9007199254740991)
static char *duplicate(const char *s) { size_t n=strlen(s)+1; char *p=malloc(n); if(p) memcpy(p,s,n); return p; }
static bool fail(CeWritingStore *s,const char *error) { snprintf(s->error,sizeof s->error,"%s",error&&*error?error:"Writing storage failed"); return false; }
static const char *str(const cJSON *o,const char *key) { cJSON *n=cJSON_GetObjectItemCaseSensitive(o,key); return cJSON_IsString(n)?n->valuestring:NULL; }
static bool valid_label(const char *value,size_t maximum,bool folder) {
    if(!value || strlen(value)>=maximum) return false;
    for(const unsigned char *p=(const unsigned char *)value;*p;p++) if(*p<32 || *p==127 || (folder && (*p=='\\' || *p=='/'))) return false;
    return !folder || (strcmp(value,".") && strcmp(value,".."));
}
static bool integer(const cJSON *value,double maximum) {
    return cJSON_IsNumber(value) && isfinite(value->valuedouble) && value->valuedouble>=0 &&
        value->valuedouble<=maximum && floor(value->valuedouble)==value->valuedouble;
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
    cJSON *folder=cJSON_GetObjectItemCaseSensitive(item,"folder"),*tags=cJSON_GetObjectItemCaseSensitive(item,"tags"),
        *status=cJSON_GetObjectItemCaseSensitive(item,"status"),*goal=cJSON_GetObjectItemCaseSensitive(item,"goal"),
        *pinned=cJSON_GetObjectItemCaseSensitive(item,"pinned"),*synopsis=cJSON_GetObjectItemCaseSensitive(item,"synopsis"),
        *material=cJSON_GetObjectItemCaseSensitive(item,"material"),*unit=cJSON_GetObjectItemCaseSensitive(item,"goalUnit"),
        *mode=cJSON_GetObjectItemCaseSensitive(item,"goalMode"),*deadline=cJSON_GetObjectItemCaseSensitive(item,"goalDeadline");
    if((folder && (!cJSON_IsString(folder) || !valid_label(folder->valuestring,sizeof info.folder,true))) ||
       (tags && (!cJSON_IsString(tags) || !valid_label(tags->valuestring,sizeof info.tags,false))) ||
       (status && !integer(status,2)) || (goal && !integer(goal,10000000)) ||
       (pinned && !cJSON_IsBool(pinned)) || (material && !cJSON_IsBool(material)) ||
       (synopsis && (!cJSON_IsString(synopsis) || !valid_synopsis(synopsis->valuestring,sizeof info.synopsis))) ||
       (unit && !integer(unit,2)) || (mode && !integer(mode,2)) ||
       (deadline && !integer(deadline,(double)MAX_TIMESTAMP))) return false;
    if(folder) snprintf(info.folder,sizeof info.folder,"%s",folder->valuestring);
    if(tags) snprintf(info.tags,sizeof info.tags,"%s",tags->valuestring);
    if(status) info.status=(unsigned)status->valuedouble;
    if(goal) info.goal=(size_t)goal->valuedouble;
    if(synopsis) snprintf(info.synopsis,sizeof info.synopsis,"%s",synopsis->valuestring);
    info.material=cJSON_IsTrue(material);
    if(unit) info.goal_unit=(unsigned)unit->valuedouble;
    if(mode) info.goal_mode=(unsigned)mode->valuedouble;
    if(deadline) info.goal_deadline=(int64_t)deadline->valuedouble;
    info.pinned=cJSON_IsTrue(pinned); if(out) *out=info; return true;
}
static bool catalog_valid(const cJSON *catalog) {
    cJSON *version=cJSON_GetObjectItemCaseSensitive(catalog,"version"),
        *articles=cJSON_GetObjectItemCaseSensitive(catalog,"articles"),
        *folders=cJSON_GetObjectItemCaseSensitive(catalog,"folders"),*entry;
    if(!cJSON_IsObject(catalog) || !integer(version,1) || version->valuedouble!=1 ||
       !cJSON_IsObject(articles) || !cJSON_IsArray(folders)) return false;
    cJSON_ArrayForEach(entry,articles) if(!note_store_valid_name(entry->string) || !article_decode(entry,NULL)) return false;
    cJSON_ArrayForEach(entry,folders) if(!cJSON_IsString(entry) || !*entry->valuestring || !valid_label(entry->valuestring,256,true)) return false;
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
    if(!catalog_valid(catalog)) {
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
static bool set_field(cJSON *item,const char *key,cJSON *value) {
    if(!value) return false;
    bool ok=cJSON_GetObjectItemCaseSensitive(item,key)?cJSON_ReplaceItemInObjectCaseSensitive(item,key,value):cJSON_AddItemToObject(item,key,value);
    if(!ok) cJSON_Delete(value); return ok;
}
static bool add_folder(cJSON *catalog,const char *folder) {
    cJSON *folders=cJSON_GetObjectItemCaseSensitive(catalog,"folders"),*entry;
    cJSON_ArrayForEach(entry,folders) if(cJSON_IsString(entry) && !strcmp(entry->valuestring,folder)) return true;
    if(!*folder) return true;
    cJSON *value=cJSON_CreateString(folder); if(!value) return false;
    if(!cJSON_AddItemToArray(folders,value)) { cJSON_Delete(value); return false; } return true;
}
bool ce_writing_article_set(CeWritingStore *s,const char *name,const CeArticleInfo *info) {
    if(!s || !s->ready) return false;
    if(!note_store_valid_name(name) || !info || !memchr(info->folder,0,sizeof info->folder) ||
       !memchr(info->tags,0,sizeof info->tags) || !memchr(info->synopsis,0,sizeof info->synopsis) ||
       !valid_label(info->folder,sizeof info->folder,true) || !valid_label(info->tags,sizeof info->tags,false) ||
       !valid_synopsis(info->synopsis,sizeof info->synopsis) || info->status>2 || info->goal>10000000 ||
       info->goal_unit>2 || info->goal_mode>2 || info->goal_deadline<0 || info->goal_deadline>MAX_TIMESTAMP)
        return fail(s,"Invalid article properties");
    cJSON *next=cJSON_Duplicate(s->catalog,true),*articles=next?cJSON_GetObjectItemCaseSensitive(next,"articles"):NULL;
    cJSON *item=articles?cJSON_GetObjectItemCaseSensitive(articles,name):NULL;
    if(!item && articles) item=cJSON_AddObjectToObject(articles,name);
    if(!cJSON_IsObject(item) || !set_field(item,"folder",cJSON_CreateString(info->folder)) ||
       !set_field(item,"tags",cJSON_CreateString(info->tags)) || !set_field(item,"status",cJSON_CreateNumber(info->status)) ||
       !set_field(item,"goal",cJSON_CreateNumber((double)info->goal)) || !set_field(item,"pinned",cJSON_CreateBool(info->pinned)) ||
       !set_field(item,"synopsis",cJSON_CreateString(info->synopsis)) || !set_field(item,"material",cJSON_CreateBool(info->material)) ||
       !set_field(item,"goalUnit",cJSON_CreateNumber(info->goal_unit)) || !set_field(item,"goalMode",cJSON_CreateNumber(info->goal_mode)) ||
       !set_field(item,"goalDeadline",cJSON_CreateNumber((double)info->goal_deadline)) || !add_folder(next,info->folder)) {
        cJSON_Delete(next); return fail(s,"Cannot prepare article properties; original preserved");
    }
    return save_catalog(s,next);
}
bool ce_writing_folder_add(CeWritingStore *s,const char *folder) {
    if(!s || !s->ready) return false;
    if(!valid_label(folder,256,true) || !*folder) return fail(s,"Enter a folder name without path separators");
    cJSON *next=cJSON_Duplicate(s->catalog,true);
    if(!next || !add_folder(next,folder)) { cJSON_Delete(next); return fail(s,"Cannot create folder"); }
    return save_catalog(s,next);
}
size_t ce_writing_folder_count(const CeWritingStore *s) { return s&&s->ready?(size_t)cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(s->catalog,"folders")):0; }
const char *ce_writing_folder_at(const CeWritingStore *s,size_t i) {
    cJSON *item=s&&s->ready?cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(s->catalog,"folders"),(int)i):NULL;
    return cJSON_IsString(item)?item->valuestring:"";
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
                            .theme=CE_PAPER_THEME_WARM,.inline_markdown=true};
}

static bool prefs_valid(const CeWritingPrefs *p) {
    return p && p->font_size>=14 && p->font_size<=26 && p->line_height_pct>=130 &&
        p->line_height_pct<=200 && p->column_width>=560 && p->column_width<=920 &&
        p->theme<=CE_PAPER_THEME_MIDNIGHT;
}

static bool optional_unsigned(const cJSON *root,const char *key,unsigned *field) {
    const cJSON *value=cJSON_GetObjectItemCaseSensitive(root,key);
    if(!value) return true;
    if(!integer(value,UINT_MAX)) return false;
    *field=(unsigned)value->valuedouble;
    return true;
}

static bool prefs_decode(const cJSON *root,CeWritingPrefs *out) {
    CeWritingPrefs p=ce_writing_prefs_default();
    const cJSON *version=cJSON_GetObjectItemCaseSensitive(root,"version");
    const cJSON *markdown=cJSON_GetObjectItemCaseSensitive(root,"inlineMarkdown");
    if(!cJSON_IsObject(root) || (version && !version_one(version)) || (markdown && !cJSON_IsBool(markdown)) ||
       !optional_unsigned(root,"fontSize",&p.font_size) || !optional_unsigned(root,"lineHeightPct",&p.line_height_pct) ||
       !optional_unsigned(root,"columnWidth",&p.column_width) || !optional_unsigned(root,"theme",&p.theme) || !prefs_valid(&p))
        return false;
    if(markdown) p.inline_markdown=cJSON_IsTrue(markdown);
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
        set_field(root,"inlineMarkdown",cJSON_CreateBool(p->inline_markdown));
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

bool ce_writing_validate_sidecar(const char *relative,const char *bytes,size_t size,char *error,size_t capacity) {
    size_t limit;
    if(!strcmp(relative,".notelab-writing/catalog.json")) limit=CATALOG_LIMIT;
    else if(!strcmp(relative,".notelab-writing/sessions.json")) limit=SESSIONS_LIMIT;
    else if(!strcmp(relative,".notelab-writing/preferences.json")) limit=PREFS_LIMIT;
    else return true;
    cJSON *root=NULL;
    if(!ce_csl_json_parse_strict_with_limit(bytes,size,limit,&root,error,capacity)) return false;
    bool ok=limit==CATALOG_LIMIT ? catalog_valid(root) : limit==SESSIONS_LIMIT ? history_decode(root,0,NULL) : prefs_decode(root,NULL);
    cJSON_Delete(root);
    if(!ok && error && capacity) snprintf(error,capacity,"Invalid writing data in %s",relative);
    return ok;
}
static cJSON *archive_load(CeWritingStore *s,bool trash,const char *id) {
    NoteStore *files=trash?&s->trash:&s->versions; char *bytes=NULL; size_t length=0;
    if(note_store_read(files,id,&bytes,&length)!=NOTE_OK) { fail(s,files->error); return NULL; }
    cJSON *record=NULL;
    ce_csl_json_parse_strict_with_limit(bytes,length,ARCHIVE_LIMIT,&record,s->error,sizeof s->error); note_store_free(bytes);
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
    if(!bytes) return fail(s,"Out of memory; original preserved");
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
    if(note_store_read(notes,name,&data,&length)!=NOTE_OK) return fail(s,notes->error);
    bool ok=memchr(data,0,length)?fail(s,"Binary NUL data cannot be archived; original preserved"):archive_write(s,true,name,data,now); note_store_free(data);
    if(!ok) return false;
    if(note_store_delete(notes,name)!=NOTE_OK) return fail(s,notes->error);
    return true;
}
bool ce_writing_trash_restore(CeWritingStore *s,NoteStore *notes,const char *id,const char *new_name) {
    if(!s || !s->ready) return false;
    cJSON *record=archive_load(s,true,id); if(!record) return false;
    const char *name=new_name?new_name:str(record,"name"),*data=str(record,"data");
    if(!note_store_valid_name(name)) { cJSON_Delete(record); return fail(s,"Invalid restore name; recovery retained"); }
    /* Prepare and validate all metadata before creating a new note. A later
     * catalog I/O failure rolls back that newly created note, never the archive. */
    cJSON *meta=cJSON_GetObjectItemCaseSensitive(record,"article");
    cJSON *next=cJSON_Duplicate(s->catalog,true),*articles=next?cJSON_GetObjectItemCaseSensitive(next,"articles"):NULL;
    bool prepared=articles!=NULL;
    if(prepared && meta) prepared=set_field(articles,name,cJSON_Duplicate(meta,true));
    else if(prepared) cJSON_DeleteItemFromObjectCaseSensitive(articles,name);
    if(prepared && meta) { const char *folder=str(meta,"folder"); if(folder) prepared=add_folder(next,folder); }
    char *bytes=prepared && catalog_valid(next)?prepare_json(s,next,CATALOG_LIMIT):NULL;
    if(!bytes) { cJSON_Delete(next); cJSON_Delete(record); return fail(s,"Cannot prepare restored properties; original and recovery unchanged"); }
    NoteResult r=note_store_create(notes,name,data,strlen(data));
    if(r!=NOTE_OK) { cJSON_free(bytes); cJSON_Delete(next); cJSON_Delete(record); return fail(s,notes->error); }
    if(!commit_catalog(s,next,bytes)) {
        char problem[256]; snprintf(problem,sizeof problem,"%s",s->error);
        bool rolled_back=note_store_delete(notes,name)==NOTE_OK;
        cJSON_Delete(record);
        if(!rolled_back) return fail(s,"Article restored but properties failed and rollback failed; recovered article and recovery copy retained");
        char message[256]; snprintf(message,sizeof message,"Restore rolled back; recovery retained: %.190s",problem);
        return fail(s,message);
    }
    /* Keep the recovery record after restore, including browser flush failure. */
    cJSON_Delete(record); return true;
}
