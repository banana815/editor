#include "writing_store.h"
#include "cJSON.h"
#include "csl_json.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <crtdbg.h>
#endif
static void clear(NoteStore *s) { NoteList list={0}; assert(note_store_list(s,&list)==NOTE_OK); for(size_t i=0;i<list.count;i++) assert(note_store_delete(s,list.names[i])==NOTE_OK); note_store_list_free(&list); }
static char *contents(CeWritingStore *s,const char *name) {
    char *data=NULL; size_t size=0;
    assert(note_store_read(&s->catalog_store,name,&data,&size)==NOTE_OK && strlen(data)==size);
    return data;
}
static void unchanged(CeWritingStore *s,const char *name,const char *expected) {
    char *data=contents(s,name); assert(!strcmp(data,expected)); free(data);
}
static void put(CeWritingStore *s,const char *name,const char *json) {
    assert(note_store_write_atomic(&s->catalog_store,name,json,strlen(json))==NOTE_OK);
}
static size_t allocation_calls,allocation_fail;
static void *test_allocate(size_t size) { ++allocation_calls; return allocation_fail && allocation_calls>=allocation_fail?NULL:malloc(size); }
static void test_restore_failures(CeWritingStore *store,NoteStore *notes,const char *id,const char *root) {
    assert(ce_writing_trash_restore(store,notes,id,"fault-restore.json"));
    assert(note_store_delete(notes,"fault-restore.json")==NOTE_OK);
    cJSON_Hooks hooks={test_allocate,free}; allocation_calls=allocation_fail=0; cJSON_InitHooks(&hooks);
    assert(ce_writing_trash_restore(store,notes,id,"fault-restore.json"));
    size_t calls=allocation_calls; cJSON_InitHooks(NULL); assert(calls>20);
    assert(note_store_delete(notes,"fault-restore.json")==NOTE_OK);
    for(size_t point=1;point<=calls;point++) {
        allocation_calls=0; allocation_fail=point; cJSON_InitHooks(&hooks);
        bool restored=ce_writing_trash_restore(store,notes,id,"fault-restore.json");
        cJSON_InitHooks(NULL); allocation_fail=0;
        assert(!restored); char *data=NULL; size_t size=0;
        assert(note_store_read(notes,"fault-restore.json",&data,&size)==NOTE_NOT_FOUND);
    }
    /* Post-create disk failure rolls back the new article, not the archive. */
    note_store_destroy(&store->catalog_store);
    assert(!ce_writing_trash_restore(store,notes,id,"rollback.json"));
    char *data=NULL; size_t size=0;
    assert(note_store_read(notes,"rollback.json",&data,&size)==NOTE_NOT_FOUND);
    char path[1024]; snprintf(path,sizeof path,"%s/.notelab-writing",root);
    assert(note_store_init(&store->catalog_store,path)==NOTE_OK);
    char *name=NULL; assert(ce_writing_archive_read(store,true,id,&name,&data)); free(name); free(data);
}
static void test_archive_bounds(CeWritingStore *store,NoteStore *notes) {
    assert(!ce_writing_snapshot(store,"bounds.json",NULL,10));
    assert(!ce_writing_snapshot(store,NULL,"text",10));
    assert(!ce_writing_snapshot(store,"bounds.json","text",-1));
    assert(!ce_writing_snapshot(store,"bounds.json","text",INT64_C(9007199254740992)));
    size_t length=16u*1024u*1024u;
    char *large=malloc(length+2); assert(large); memset(large,1,length+1); large[length]=0;
    assert(note_store_create(notes,"bounds.json",large,length)==NOTE_OK);
    assert(ce_writing_trash_note(store,notes,"bounds.json",INT64_C(9007199254740991)));
    CeArchiveList list={0}; assert(ce_writing_archive_list(store,true,"bounds.json",&list) && list.count==1);
    char *owner=NULL,*data=NULL;
    assert(ce_writing_archive_read(store,true,list.entries[0].id,&owner,&data));
    assert(strlen(data)==length && !memcmp(data,large,length)); free(owner); free(data);
    assert(ce_writing_trash_restore(store,notes,list.entries[0].id,NULL));
    size_t size=0; assert(note_store_read(notes,"bounds.json",&data,&size)==NOTE_OK && size==length && !memcmp(data,large,length)); free(data);
    large[length]=1; large[length+1]=0;
    assert(note_store_save(notes,"bounds.json",large,length+1)==NOTE_OK);
    assert(!ce_writing_trash_note(store,notes,"bounds.json",100));
    assert(note_store_read(notes,"bounds.json",&data,&size)==NOTE_OK && size==length+1); free(data);
    const char invalid[]={(char)0xff}; assert(note_store_save(notes,"bounds.json",invalid,sizeof invalid)==NOTE_OK);
    assert(!ce_writing_trash_note(store,notes,"bounds.json",100));
    assert(note_store_read(notes,"bounds.json",&data,&size)==NOTE_OK && size==1 && (unsigned char)data[0]==0xff); free(data);
    assert(note_store_delete(notes,"bounds.json")==NOTE_OK);
    assert(note_store_delete(&store->trash,list.entries[0].id)==NOTE_OK); ce_writing_archive_list_free(&list); free(large);
    const char *bad[]={"{\"name\":\"bad.json\",\"data\":\"x\",\"time\":1.5}",
        "{\"name\":\"bad.json\",\"data\":\"x\\u0000hidden\",\"time\":1}",
        "{\"name\":\"bad.json\",\"data\":\"x\",\"time\":9007199254740992}"};
    for(size_t i=0;i<sizeof bad/sizeof *bad;i++) {
        assert(note_store_create(&store->trash,"invalid.json",bad[i],strlen(bad[i]))==NOTE_OK);
        owner=data=NULL; assert(!ce_writing_archive_read(store,true,"invalid.json",&owner,&data) && !owner && !data);
        assert(note_store_delete(&store->trash,"invalid.json")==NOTE_OK);
    }
}
static void test_catalog_validation(CeWritingStore *store,const char *root) {
    char *valid=NULL; size_t size=0; assert(note_store_read(&store->catalog_store,"catalog.json",&valid,&size)==NOTE_OK);
    const char *fields[]={"\"folder\":3","\"tags\":null","\"pinned\":1","\"goal\":1.5","\"status\":\"draft\"",
        "\"synopsis\":false","\"synopsis\":\"tab\\there\"","\"synopsis\":\"\\u007f\"","\"synopsis\":\"a\\u0000b\"",
        "\"material\":1","\"goalUnit\":3","\"goalMode\":-1","\"goalMode\":1.2","\"goalDeadline\":-1",
        "\"goalDeadline\":9007199254740992"};
    for(size_t i=0;i<sizeof fields/sizeof *fields;i++) {
        char bad[256]; snprintf(bad,sizeof bad,"{\"version\":1,\"articles\":{\"bad.json\":{%s}},\"folders\":[]}",fields[i]);
        assert(note_store_save(&store->catalog_store,"catalog.json",bad,strlen(bad))==NOTE_OK); ce_writing_store_close(store);
        assert(!ce_writing_store_open(store,root));
        char path[1024]; snprintf(path,sizeof path,"%s/.notelab-writing",root); NoteStore repair={0};
        assert(note_store_init(&repair,path)==NOTE_OK); char *unchanged=NULL; size_t n=0;
        assert(note_store_read(&repair,"catalog.json",&unchanged,&n)==NOTE_OK && !strcmp(unchanged,bad)); free(unchanged);
        assert(note_store_save(&repair,"catalog.json",valid,size)==NOTE_OK); note_store_destroy(&repair);
        assert(ce_writing_store_open(store,root));
    }
    free(valid);
}
static void test_invalid_article(CeWritingStore *s,const CeArticleInfo *good) {
    char *original=contents(s,"catalog.json");
    for(int i=0;i<9;i++) {
        CeArticleInfo bad=*good;
        switch(i) {
        case 0: bad.goal_unit=3; break;
        case 1: bad.goal_mode=UINT_MAX; break;
        case 2: bad.goal_deadline=-1; break;
        case 3: bad.goal_deadline=INT64_C(9007199254740992); break;
        case 4: strcpy(bad.synopsis,"a\rb"); break;
        case 5: strcpy(bad.synopsis,"a\tb"); break;
        case 6: strcpy(bad.synopsis,"\x7f"); break;
        case 7: strcpy(bad.synopsis,"\xc0\xaf"); break;
        default: memset(bad.synopsis,'x',sizeof bad.synopsis); break;
        }
        assert(!ce_writing_article_set(s,"文章.json",&bad));
    }
    CeArticleInfo read={0};
    assert(ce_writing_article_get(s,"文章.json",&read) && !strcmp(read.synopsis,good->synopsis) &&
           read.goal_mode==good->goal_mode && read.goal_deadline==good->goal_deadline);
    unchanged(s,"catalog.json",original); free(original);
}

static void test_preferences(CeWritingStore *s) {
    CeWritingPrefs p={0},read={0};
    assert(ce_writing_prefs_get(s,&p));
    assert(p.font_size==18 && p.line_height_pct==155 && p.column_width==720 && p.theme==CE_PAPER_THEME_WARM && p.inline_markdown);
    char *missing=NULL; size_t size=0;
    assert(note_store_read(&s->catalog_store,"preferences.json",&missing,&size)==NOTE_NOT_FOUND);
    put(s,"preferences.json","{\"version\":1,\"future\":{\"n\":4503599627370501},\"FontSize\":\"private\"}");
    p=(CeWritingPrefs){14,130,560,CE_PAPER_THEME_WARM,false};
    assert(ce_writing_prefs_set(s,&p) && ce_writing_prefs_get(s,&read));
    assert(read.font_size==14 && read.line_height_pct==130 && read.column_width==560 && read.theme==0 && !read.inline_markdown);
    p=(CeWritingPrefs){26,200,920,CE_PAPER_THEME_MIDNIGHT,true};
    assert(ce_writing_prefs_set(s,&p) && ce_writing_prefs_get(s,&read));
    assert(read.font_size==26 && read.line_height_pct==200 && read.column_width==920 && read.theme==3 && read.inline_markdown);
    char *original=contents(s,"preferences.json");
    assert(strstr(original,"\"future\":{\"n\":4503599627370501}") && strstr(original,"\"FontSize\":\"private\""));
    for(int i=0;i<7;i++) {
        CeWritingPrefs bad=p;
        switch(i) {
        case 0: bad.font_size=13; break;
        case 1: bad.font_size=27; break;
        case 2: bad.line_height_pct=129; break;
        case 3: bad.line_height_pct=201; break;
        case 4: bad.column_width=559; break;
        case 5: bad.column_width=921; break;
        default: bad.theme=4; break;
        }
        assert(!ce_writing_prefs_set(s,&bad));
    }
    unchanged(s,"preferences.json",original);
    const char *invalid[]={"{broken","{\"theme\":1,\"theme\":1}","{\"inlineMarkdown\":1}","{\"fontSize\":18.5}",
        "{\"columnWidth\":559}","{\"theme\":4}","{\"version\":2}"};
    for(size_t i=0;i<sizeof invalid/sizeof *invalid;i++) {
        put(s,"preferences.json",invalid[i]);
        assert(!ce_writing_prefs_get(s,&read) && read.font_size==26 && read.inline_markdown);
        assert(!ce_writing_prefs_set(s,&p));
        unchanged(s,"preferences.json",invalid[i]);
    }
    put(s,"preferences.json",original); free(original);
}

static void test_sessions(CeWritingStore *s) {
    const int64_t today=INT64_C(1709251200),day=86400; /* 2024-03-01 UTC */
    CeWritingHistorySummary h;
    assert(ce_writing_session_record(s,today,0,0));
    assert(ce_writing_session_summary(s,today,&h) && h.recent_count==7 && h.best_streak==0 && !h.today_words);
    char *missing=NULL; size_t size=0;
    assert(note_store_read(&s->catalog_store,"sessions.json",&missing,&size)==NOTE_NOT_FOUND);
    assert(!strcmp(h.recent[0].date,"2024-02-24") && !strcmp(h.recent[6].date,"2024-03-01"));
    put(s,"sessions.json","{\"version\":1,\"days\":{\"2024-02-29\":{\"words\":0,\"chars\":0,\"sessions\":0,\"extra\":true}},\"future\":[1,2]}");
    /* An older four-day run, inserted out of order and outside the window. */
    const int offsets[]={10,12,9,11};
    for(size_t i=0;i<4;i++) assert(ce_writing_session_record(s,today-offsets[i]*day,10,0));
    assert(ce_writing_session_record(s,today-7*day,200,20)); /* just outside this week */
    assert(ce_writing_session_record(s,today-6*day,30,3));
    assert(ce_writing_session_record(s,today-2*day,10,2));
    assert(ce_writing_session_record(s,today-1,0,3));
    assert(ce_writing_session_record(s,today-day,4,0)); /* same leap day */
    assert(ce_writing_session_summary(s,today,&h));
    assert(h.current_streak==2 && h.best_streak==4 && !h.today_chars && !h.today_words);
    assert(h.week_chars==44 && h.week_words==8 && h.recent[0].chars==30);
    assert(!strcmp(h.recent[5].date,"2024-02-29") && h.recent[5].sessions==2 && h.recent[5].words==3 && h.recent[5].chars==4);
    assert(ce_writing_session_record(s,today+day-1,5,1) && ce_writing_session_summary(s,today,&h));
    assert(h.current_streak==3 && h.best_streak==4 && h.today_words==1 && h.today_chars==5 && h.week_chars==49 && h.week_words==9);
    assert(ce_writing_session_summary(s,today+day,&h) && h.current_streak==3 && h.week_chars==19);
    assert(ce_writing_session_summary(s,today+2*day,&h) && !h.current_streak && h.best_streak==4);
    assert(ce_writing_session_record(s,today+2*day,0,1) && ce_writing_session_summary(s,today+2*day,&h) && h.current_streak==1);
    assert(ce_writing_session_record(s,-1,1,1) && ce_writing_session_record(s,0,2,2));
    assert(ce_writing_session_summary(s,0,&h) && h.current_streak==2 && !strcmp(h.recent[5].date,"1969-12-31") &&
           !strcmp(h.recent[6].date,"1970-01-01") && h.week_chars==3);
    char *original=contents(s,"sessions.json");
    assert(strstr(original,"\"future\":[1,2]") && strstr(original,"\"extra\":true"));
    assert(!ce_writing_session_record(s,INT64_MAX,1,0) && !ce_writing_session_summary(s,INT64_MIN,&h));
    assert(!ce_writing_session_record(s,today,SIZE_MAX,0));
    unchanged(s,"sessions.json",original);
    const char *invalid[]={"{bad","{\"version\":1,\"days\":[]}","{\"version\":2,\"days\":{}}",
        "{\"version\":1,\"days\":{\"2023-02-29\":{\"chars\":0,\"words\":1,\"sessions\":1}}}",
        "{\"version\":1,\"days\":{\"2024-2-29\":{\"chars\":0,\"words\":1,\"sessions\":1}}}",
        "{\"version\":1,\"days\":{\"2024-02-29\":{\"chars\":-1,\"words\":1,\"sessions\":1}}}",
        "{\"version\":1,\"days\":{\"2024-02-29\":{\"chars\":1,\"words\":1.5,\"sessions\":1}}}",
        "{\"version\":1,\"days\":{\"2024-02-29\":{\"chars\":1,\"words\":1}}}"};
    for(size_t i=0;i<sizeof invalid/sizeof *invalid;i++) {
        put(s,"sessions.json",invalid[i]);
        assert(!ce_writing_session_summary(s,today,&h) && h.today_chars==2);
        assert(ce_writing_session_record(s,today,0,0) && !ce_writing_session_record(s,today,1,1));
        unchanged(s,"sessions.json",invalid[i]);
    }
    const char *full="{\"version\":1,\"days\":{\"2024-03-01\":{\"chars\":0,\"words\":0,\"sessions\":4294967295}}}";
    put(s,"sessions.json",full);
    assert(!ce_writing_session_record(s,today,1,1)); unchanged(s,"sessions.json",full);
    put(s,"sessions.json",original); free(original);
}

static void test_sidecar_limit(CeWritingStore *s,bool history) {
    const char *name=history?"sessions.json":"preferences.json";
    const char *prefix=history?"{\"version\":1,\"days\":{},\"padding\":\"":"{\"version\":1,\"padding\":\"";
    size_t limit=history?1024u*1024u:64u*1024u;
    char *original=contents(s,name),*padded=malloc(limit+2); assert(padded);
    size_t start=strlen(prefix);
    memcpy(padded,prefix,start); memset(padded+start,'x',limit-2-start);
    memcpy(padded+limit-2,"\"}",3); put(s,name,padded);
    CeWritingPrefs prefs=ce_writing_prefs_default(); CeWritingHistorySummary summary;
    assert(history?ce_writing_session_summary(s,0,&summary):ce_writing_prefs_get(s,&prefs));
    /* Adding known fields would exceed the print budget. */
    assert(!(history?ce_writing_session_record(s,0,1,1):ce_writing_prefs_set(s,&prefs)));
    unchanged(s,name,padded);
    padded[limit]=' '; padded[limit+1]=0; put(s,name,padded);
    assert(!(history?ce_writing_session_summary(s,0,&summary):ce_writing_prefs_get(s,&prefs)));
    assert(!(history?ce_writing_session_record(s,0,1,1):ce_writing_prefs_set(s,&prefs)));
    unchanged(s,name,padded); put(s,name,original); free(original); free(padded);
}
static bool update_metadata(CeWritingStore *s,unsigned kind) {
    if(kind==0) {
        CeArticleInfo info={0}; strcpy(info.synopsis,"修订\nsynopsis"); info.goal_unit=1;
        return ce_writing_article_set(s,"faults.json",&info);
    }
    if(kind==1) return ce_writing_session_record(s,0,3,1);
    CeWritingPrefs prefs=ce_writing_prefs_default();
    return ce_writing_prefs_set(s,&prefs);
}
static void test_metadata_allocations(CeWritingStore *s) {
    const char *names[]={"catalog.json","sessions.json","preferences.json"};
    cJSON_Hooks hooks={test_allocate,free};
    for(unsigned kind=0;kind<3;kind++) {
        /* Count the update path with an existing entry, then fail each
         * allocation in turn, including final serialization/validation. */
        assert(update_metadata(s,kind));
        allocation_calls=allocation_fail=0; cJSON_InitHooks(&hooks);
        assert(update_metadata(s,kind));
        size_t calls=allocation_calls; cJSON_InitHooks(NULL); assert(calls>10);
        char *original=contents(s,names[kind]);
        for(size_t point=1;point<=calls;point++) {
            allocation_calls=0; allocation_fail=point; cJSON_InitHooks(&hooks);
            bool ok=update_metadata(s,kind);
            cJSON_InitHooks(NULL); allocation_fail=0; assert(!ok);
            unchanged(s,names[kind],original);
        }
        free(original);
    }
}
int main(int argc,char **argv) {
#ifdef _MSC_VER
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
#endif
#ifdef _WIN32
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE); _CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
#endif
    assert(argc==2); NoteStore notes={0}; assert(note_store_init(&notes,argv[1])==NOTE_OK);
    /* Reset our CTest sidecars before opening, even after an interrupted
     * corruption or fault-injection test. */
    char path[1024]; snprintf(path,sizeof path,"%s/.notelab-writing",argv[1]);
    NoteStore fixture={0}; assert(note_store_init(&fixture,path)==NOTE_OK);
    clear(&fixture);
    const char *legacy="{\"version\":1,\"folders\":[],\"articles\":{\"文章.json\":{\"pinned\":true,\"goal\":6,"
        "\"Material\":\"legacy extension\"}},\"unknownRoot\":{\"nested\":[true,2]}}";
    assert(note_store_create(&fixture,"catalog.json",legacy,strlen(legacy))==NOTE_OK);
    note_store_destroy(&fixture);
    CeWritingStore store={0}; assert(ce_writing_store_open(&store,argv[1]));
    clear(&notes); clear(&store.versions); clear(&store.trash);
    CeArticleInfo info={0},read={0}; strcpy(info.folder,"博客文章"); strcpy(info.tags,"写作, C语言"); info.pinned=true; info.status=1; info.goal=1200;
    assert(ce_writing_article_get(&store,"文章.json",&read) && read.goal==6 && read.pinned);
    assert(!*read.synopsis && !read.material && !read.goal_unit && !read.goal_mode && !read.goal_deadline);
    strcpy(info.synopsis,"大纲 · café\nSecond line 🙂"); info.material=true;
    info.goal_unit=2; info.goal_mode=1; info.goal_deadline=INT64_C(9007199254740991);
    assert(ce_writing_article_set(&store,"文章.json",&info)); assert(ce_writing_article_get(&store,"文章.json",&read));
    assert(!strcmp(info.folder,read.folder)&&read.pinned&&read.status==1&&read.goal==1200);
    assert(ce_writing_folder_add(&store,"空文件夹")); assert(ce_writing_folder_count(&store)>=2);
    char *catalog=NULL;size_t bytes=0;assert(note_store_read(&store.catalog_store,"catalog.json",&catalog,&bytes)==NOTE_OK);
    cJSON *json=cJSON_Parse(catalog);free(catalog);assert(json);
    cJSON *item=cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(json,"articles"),"文章.json");
    assert(cJSON_AddStringToObject(item,"future","保留"));
    assert(cJSON_AddNumberToObject(item,"futureNumber",4503599627370501.0));
    catalog=ce_csl_json_print_exact(json);cJSON_Delete(json);assert(catalog);
    assert(note_store_save(&store.catalog_store,"catalog.json",catalog,strlen(catalog))==NOTE_OK);cJSON_free(catalog);
    ce_writing_store_close(&store);assert(ce_writing_store_open(&store,argv[1]));info.goal=2400;assert(ce_writing_article_set(&store,"文章.json",&info));
    assert(ce_writing_article_get(&store,"文章.json",&read) && !strcmp(read.synopsis,info.synopsis) && read.material &&
           read.goal_unit==2 && read.goal_mode==1 && read.goal_deadline==info.goal_deadline);
    assert(note_store_read(&store.catalog_store,"catalog.json",&catalog,&bytes)==NOTE_OK);
    assert(strstr(catalog,"future")&&strstr(catalog,"保留")&&strstr(catalog,"4503599627370501")&&
           strstr(catalog,"\"unknownRoot\":{\"nested\":[true,2]}")&&strstr(catalog,"\"Material\":\"legacy extension\""));free(catalog);
    test_catalog_validation(&store,argv[1]);
    test_invalid_article(&store,&info);
    test_preferences(&store);
    test_sessions(&store);
    test_sidecar_limit(&store,false); test_sidecar_limit(&store,true);
    test_metadata_allocations(&store);
    strcpy(info.folder,"../bad");assert(!ce_writing_article_set(&store,"文章.json",&info));assert(ce_writing_article_get(&store,"文章.json",&read)&&read.goal==2400);
    const char *first="<p>original 中文🙂</p>",*second="<p>revised</p>";
    assert(note_store_create(&notes,"文章.json",first,strlen(first))==NOTE_OK);
    assert(ce_writing_snapshot(&store,"文章.json",first,10));assert(ce_writing_snapshot(&store,"文章.json",first,11));assert(ce_writing_snapshot(&store,"文章.json",second,20));
    CeArchiveList versions={0};assert(ce_writing_archive_list(&store,false,"文章.json",&versions)&&versions.count==2&&versions.entries[0].timestamp==20);
    char *name=NULL,*data=NULL;assert(ce_writing_archive_read(&store,false,versions.entries[1].id,&name,&data));assert(!strcmp(name,"文章.json")&&!strcmp(data,first));free(name);free(data);
    assert(ce_writing_trash_note(&store,&notes,"文章.json",30));assert(note_store_read(&notes,"文章.json",&data,&bytes)==NOTE_NOT_FOUND);
    CeArchiveList trash={0};assert(ce_writing_archive_list(&store,true,NULL,&trash)&&trash.count==1);
    assert(ce_writing_trash_restore(&store,&notes,trash.entries[0].id,NULL));assert(note_store_read(&notes,"文章.json",&data,&bytes)==NOTE_OK&&!strcmp(data,first));free(data);
    assert(!ce_writing_trash_restore(&store,&notes,trash.entries[0].id,NULL));assert(note_store_read(&notes,"文章.json",&data,&bytes)==NOTE_OK&&!strcmp(data,first));free(data);
    assert(ce_writing_trash_restore(&store,&notes,trash.entries[0].id,"恢复副本.json"));assert(ce_writing_article_get(&store,"恢复副本.json",&read)&&read.goal==2400&&read.pinned);
    assert(read.material && read.goal_unit==2 && read.goal_mode==1 && read.goal_deadline==info.goal_deadline && !strcmp(read.synopsis,info.synopsis));
    test_restore_failures(&store,&notes,trash.entries[0].id,argv[1]);
    test_archive_bounds(&store,&notes);
    note_store_destroy(&store.trash);assert(!ce_writing_trash_note(&store,&notes,"文章.json",40));
    assert(note_store_read(&notes,"文章.json",&data,&bytes)==NOTE_OK&&!strcmp(data,first));free(data);
    ce_writing_archive_list_free(&versions);ce_writing_archive_list_free(&trash);
    assert(note_store_save(&store.catalog_store,"catalog.json","{broken",7)==NOTE_OK);ce_writing_store_close(&store);
    assert(!ce_writing_store_open(&store,argv[1]));
    /* Restore only the intentionally corrupted fixture for repeatable runs. */
    assert(note_store_init(&fixture,path)==NOTE_OK);assert(note_store_delete(&fixture,"catalog.json")==NOTE_OK);note_store_destroy(&fixture);
    ce_writing_store_close(&store);note_store_destroy(&notes);puts("Writing catalog, snapshots, trash and failure preservation passed");return 0;
}
