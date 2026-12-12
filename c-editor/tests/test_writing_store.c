#include "writing_store.h"
#include "workspace_backup.h"
#include "cJSON.h"
#include "../src/writing_internal.h"
#include "fault_alloc.h"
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
static void test_restore_failures(CeWritingStore *store,NoteStore *notes,const char *id,const char *root) {
    assert(ce_writing_trash_restore(store,notes,id,"fault-restore.json"));
    assert(note_store_delete(notes,"fault-restore.json")==NOTE_OK);
    fault_begin(0);
    assert(ce_writing_trash_restore(store,notes,id,"fault-restore.json"));
    size_t calls=fault_end(); assert(calls>20);
    assert(note_store_delete(notes,"fault-restore.json")==NOTE_OK);
    size_t live=fault_live,bytes=fault_bytes;
    for(size_t point=1;point<=calls;point++) {
        fault_begin(point);
        bool restored=ce_writing_trash_restore(store,notes,id,"fault-restore.json");
        fault_end(); assert(fault_live==live && fault_bytes==bytes);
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
    bool archived=ce_writing_trash_note(store,notes,"bounds.json",INT64_C(9007199254740991));
    if(!archived) fprintf(stderr,"Cannot archive escaped 16 MiB fixture: %s\n",store->error);
    assert(archived);
    CeArchiveList list={0}; assert(ce_writing_archive_list(store,true,"bounds.json",&list) && list.count==1);
    char *owner=NULL,*data=NULL;
    assert(ce_writing_archive_read(store,true,list.entries[0].id,&owner,&data));
    assert(strlen(data)==length && !memcmp(data,large,length)); free(owner); free(data);
    bool restored=ce_writing_trash_restore(store,notes,list.entries[0].id,NULL);
    if(!restored) fprintf(stderr,"Cannot restore escaped 16 MiB fixture: %s\n",store->error);
    assert(restored);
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
        "\"goalDeadline\":9007199254740992","\"order\":-1000001","\"order\":1000001","\"order\":-1.5","\"order\":\"1\"",
        "\"folder\":\"A/../B\""};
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
static void test_synopsis(CeWritingStore *s,const char *name) {
    assert(!*ce_writing_article_synopsis(s,name));
    char maximum[4*CE_SYNOPSIS_MAX_CHARACTERS+2]="";
    for(int i=0;i<CE_SYNOPSIS_MAX_CHARACTERS;i++) strcat(maximum,"🌿");
    assert(ce_writing_article_set_synopsis(s,name,maximum));
    strcat(maximum,"!");
    assert(!ce_writing_article_set_synopsis(s,name,maximum));
    maximum[strlen(maximum)-1]=0;
    const char *invalid[]={"first\nsecond","first\tsecond","a\xe2\x80\xa8z","\xf0\x9f"};
    for(size_t i=0;i<sizeof invalid/sizeof *invalid;i++)
        assert(!ce_writing_article_set_synopsis(s,name,invalid[i]));
    assert(!strcmp(ce_writing_article_synopsis(s,name),maximum));
    assert(ce_writing_article_set_synopsis(s,name,"") && !*ce_writing_article_synopsis(s,name));
    assert(ce_writing_article_set_synopsis(s,name,"旁白视角 / POV 🙂"));
}
static bool check_material_row(size_t file,const CeArticleInfo *info,void *context) {
    size_t *visited=context;
    assert(file==(*visited)++ && info->material==(file==1));
    return true;
}
static void test_material(CeWritingStore *s,NoteStore *notes,const char *root,const char *body) {
    CeArticleInfo info;
    assert(ce_writing_article_get(s,"文章.json",&info) && !info.material);
    info.material=true; assert(ce_writing_article_set(s,"文章.json",&info));
    note_store_destroy(&s->catalog_store);
    info.material=false;
    assert(!ce_writing_article_set(s,"文章.json",&info));
    assert(ce_writing_article_get(s,"文章.json",&info) && info.material);
    ce_writing_store_close(s);
    assert(ce_writing_store_open(s,root) && ce_writing_article_get(s,"文章.json",&info) && info.material);
    char *rows[]={"legacy-goal.json","文章.json","未登记.md"};
    NoteList files={.names=rows,.count=3};
    size_t visited=0;
    assert(ce_writing_visit_articles(s,&files,check_material_row,&visited) && visited==3);
    char *bytes=NULL; size_t size=0;
    assert(note_store_read(notes,"文章.json",&bytes,&size)==NOTE_OK && size==strlen(body) && !memcmp(bytes,body,size));
    free(bytes);
}
static void test_material_backup(const char *root,const char *body) {
    unsigned char *zip=NULL; size_t size=0;
    char error[256],*relative=NULL,*staged=NULL;
    assert(ce_workspace_backup(root,&zip,&size,error,sizeof error));
    assert(ce_workspace_restore_stage(root,zip,size,&relative,&staged,error,sizeof error));
    free(zip);
    CeWritingStore restored={0}; CeArticleInfo info;
    assert(ce_writing_store_open(&restored,staged));
    assert(ce_writing_article_get(&restored,"恢复副本.json",&info) && info.material);
    assert(ce_writing_article_get(&restored,"legacy-goal.json",&info) && !info.material);
    ce_writing_store_close(&restored);
    NoteStore notes={0}; char *copy=NULL;
    assert(note_store_init(&notes,staged)==NOTE_OK && note_store_read(&notes,"恢复副本.json",&copy,&size)==NOTE_OK);
    assert(size==strlen(body) && !memcmp(copy,body,size));
    free(copy); note_store_destroy(&notes); free(relative); free(staged);
}
static void test_invalid_article(CeWritingStore *s,const CeArticleInfo *good) {
    char *original=contents(s,"catalog.json");
    for(int i=0;i<11;i++) {
        CeArticleInfo bad=*good;
        switch(i) {
        case 0: bad.goal_unit=3; break;
        case 1: bad.goal_mode=UINT_MAX; break;
        case 2: bad.goal_deadline=-1; break;
        case 3: bad.goal_deadline=INT64_C(9007199254740992); break;
        case 4: memcpy(bad.synopsis,"a\rb",sizeof "a\rb"); break;
        case 5: memcpy(bad.synopsis,"a\tb",sizeof "a\tb"); break;
        case 6: memcpy(bad.synopsis,"\x7f",sizeof "\x7f"); break;
        case 7: memcpy(bad.synopsis,"\xc0\xaf",sizeof "\xc0\xaf"); break;
        case 8: memset(bad.synopsis,'x',sizeof bad.synopsis); break;
        case 9: bad.order=-1000001; break;
        default: bad.order=1000001; break;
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
    assert(p.font_size==18 && p.line_height_pct==155 && p.column_width==720 && p.theme==CE_PAPER_THEME_WARM && p.inline_markdown && !p.export_style);
    assert(p.focus_scope==CE_FOCUS_SCOPE_OFF && p.smart_typography && !*p.custom_style);
    char *missing=NULL; size_t size=0;
    assert(note_store_read(&s->catalog_store,"preferences.json",&missing,&size)==NOTE_NOT_FOUND);
    put(s,"preferences.json","{\"version\":1,\"future\":{\"n\":4503599627370501},\"FontSize\":\"private\"}");
    assert(ce_writing_prefs_get(s,&read) && !read.export_style && !*read.custom_style && read.focus_scope==CE_FOCUS_SCOPE_OFF && read.smart_typography);
    p=(CeWritingPrefs){14,130,560,CE_PAPER_THEME_WARM,false};
    assert(ce_writing_prefs_set(s,&p) && ce_writing_prefs_get(s,&read));
    assert(read.font_size==14 && read.line_height_pct==130 && read.column_width==560 && read.theme==0 && !read.inline_markdown);
    p=(CeWritingPrefs){26,200,920,CE_PAPER_THEME_MIDNIGHT,true,3};
    memcpy(p.custom_style,"校样.一",sizeof "校样.一");
    assert(ce_writing_prefs_set(s,&p) && ce_writing_prefs_get(s,&read));
    assert(read.font_size==26 && read.line_height_pct==200 && read.column_width==920 && read.theme==3 && read.inline_markdown && read.export_style==3);
    for(int i=0;i<=3;i++) {
        p.focus_scope=(CeFocusScope)i; p.smart_typography=(i%2)==0;
        assert(ce_writing_prefs_set(s,&p) && ce_writing_prefs_get(s,&read));
        assert(read.focus_scope==p.focus_scope && read.smart_typography==p.smart_typography && !strcmp(read.custom_style,p.custom_style));
    }
    char *original=contents(s,"preferences.json");
    assert(strstr(original,"\"future\":{\"n\":4503599627370501}") && strstr(original,"\"FontSize\":\"private\""));
    assert(strstr(original,"\"exportStyle\":3") && strstr(original,"\"focusScope\":3") && strstr(original,"\"smartTypography\":false"));
    assert(strstr(original,"\"customStyle\":\"校样.一\""));
    for(int i=0;i<13;i++) {
        CeWritingPrefs bad=p;
        switch(i) {
        case 0: bad.font_size=13; break;
        case 1: bad.font_size=27; break;
        case 2: bad.line_height_pct=129; break;
        case 3: bad.line_height_pct=201; break;
        case 4: bad.column_width=559; break;
        case 5: bad.column_width=921; break;
        case 6: bad.theme=4; break;
        case 7: bad.export_style=4; break;
        case 8: bad.focus_scope=(CeFocusScope)-1; break;
        case 9: bad.focus_scope=(CeFocusScope)4; break;
        case 10: memcpy(bad.custom_style,"../x",sizeof "../x"); break;
        case 11: memcpy(bad.custom_style,"x\\y",sizeof "x\\y"); break;
        default: memset(bad.custom_style,'x',sizeof bad.custom_style); break;
        }
        assert(!ce_writing_prefs_set(s,&bad));
    }
    unchanged(s,"preferences.json",original);
    const char *invalid[]={"{broken","{\"theme\":1,\"theme\":1}","{\"inlineMarkdown\":1}","{\"fontSize\":18.5}",
        "{\"columnWidth\":559}","{\"theme\":4}","{\"exportStyle\":-1}","{\"exportStyle\":4}","{\"exportStyle\":1.5}","{\"version\":2}",
        "{\"focusScope\":-1}","{\"focusScope\":4}","{\"focusScope\":1.5}","{\"focusScope\":\"1\"}",
        "{\"smartTypography\":1}","{\"smartTypography\":null}","{\"customStyle\":false}","{\"customStyle\":null}",
        "{\"customStyle\":\"../x\"}","{\"customStyle\":\"a\\\\b\"}","{\"customStyle\":\"CON\"}"};
    for(size_t i=0;i<sizeof invalid/sizeof *invalid;i++) {
        put(s,"preferences.json",invalid[i]);
        assert(!ce_writing_prefs_get(s,&read) && read.font_size==26 && read.inline_markdown);
        assert(read.focus_scope==CE_FOCUS_SCOPE_LINE && !read.smart_typography && !strcmp(read.custom_style,p.custom_style));
        assert(!ce_writing_prefs_set(s,&p));
        unchanged(s,"preferences.json",invalid[i]);
    }
    put(s,"preferences.json","{\"focusScope\":2}");
    assert(ce_writing_prefs_get(s,&read) && read.focus_scope==CE_FOCUS_SCOPE_SENTENCE && read.smart_typography);
    put(s,"preferences.json","{\"smartTypography\":false}");
    assert(ce_writing_prefs_get(s,&read) && read.focus_scope==CE_FOCUS_SCOPE_OFF && !read.smart_typography);
    memset(p.custom_style,'s',sizeof p.custom_style-1); p.custom_style[sizeof p.custom_style-1]=0;
    assert(ce_writing_prefs_set(s,&p) && ce_writing_prefs_get(s,&read) && !strcmp(read.custom_style,p.custom_style));
    char too_long[160]; snprintf(too_long,sizeof too_long,"{\"customStyle\":\"%sx\"}",p.custom_style);
    put(s,"preferences.json",too_long);
    assert(!ce_writing_prefs_get(s,&read) && !strcmp(read.custom_style,p.custom_style));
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
        CeArticleInfo info={.synopsis="修订\nsynopsis",.goal_unit=1};
        return ce_writing_article_set(s,"faults.json",&info);
    }
    if(kind==1) return ce_writing_session_record(s,0,3,1);
    CeWritingPrefs prefs=ce_writing_prefs_default();
    return ce_writing_prefs_set(s,&prefs);
}
static void test_metadata_allocations(CeWritingStore *s) {
    const char *names[]={"catalog.json","sessions.json","preferences.json"};
    for(unsigned kind=0;kind<3;kind++) {
        /* Count the update path with an existing entry, then fail each
         * allocation in turn, including final serialization/validation. */
        assert(update_metadata(s,kind));
        fault_begin(0);
        assert(update_metadata(s,kind));
        size_t calls=fault_end(); assert(calls>10);
        char *original=contents(s,names[kind]);
        size_t live=fault_live,bytes=fault_bytes;
        for(size_t point=1;point<=calls;point++) {
            fault_begin(point);
            bool ok=update_metadata(s,kind);
            fault_end(); assert(!ok && fault_live==live && fault_bytes==bytes);
            unchanged(s,names[kind],original);
        }
        free(original);
    }
}
static void test_tag_and_filter_matching(void) {
    const char *tags=" #Draft ，中文、 C Language ;Résumé； #灯塔, , # ";
    assert(ce_writing_tags_match(tags,"#中文;DRAFT，c language、灯塔；Résumé","未用"));
    assert(ce_writing_tags_match(tags,"draft,draft","C,稿"));
    assert(!ce_writing_tags_match(tags,"中文,缺失",""));
    assert(!ce_writing_tags_match(tags,"","其他；#c LANGUAGE"));
    assert(!ce_writing_tags_match(tags,"Draft","draft"));
    assert(!ce_writing_tags_match(tags,"lang","") && !ce_writing_tags_match(tags,"RÉSUMÉ",""));
    assert(ce_writing_tags_match(NULL," ;#，",NULL) && !ce_writing_tags_match("", "x",""));
    assert(ce_writing_folder_matches("A/B/C","A/B") && ce_writing_folder_matches("A/B","A/B"));
    assert(ce_writing_folder_matches("A/B","") && ce_writing_folder_matches("",""));
    assert(!ce_writing_folder_matches("A/Beta","A/B") && !ce_writing_folder_matches("A","A/B") && !ce_writing_folder_matches("","A"));

    CeArticleInfo info={.folder="书稿/第一部",.tags="Research，Résumé、#中文",.synopsis="The Lighthouse 灯塔",.status=1};
    CeSmartFilter f={.folder="书稿",.include_tags="research;中文",.exclude_tags="spoiler",.status=2,.material_mode=CE_MATERIAL_EXCLUDE};
    const char *keywords[]={"","CHAPTER","第一","SEAR","LIGHT","灯塔"};
    for(size_t i=0;i<sizeof keywords/sizeof *keywords;i++) {
        assert(strlen(keywords[i])<sizeof f.keyword); memcpy(f.keyword,keywords[i],strlen(keywords[i])+1); assert(ce_writing_filter_matches(&f,"first-chapter.md",&info));
    }
    memcpy(f.keyword,"RÉSUMÉ",sizeof "RÉSUMÉ"); assert(!ce_writing_filter_matches(&f,"first-chapter.md",&info)); *f.keyword=0;
    f.material_mode=CE_MATERIAL_ONLY; assert(!ce_writing_filter_matches(&f,"a.md",&info));
    info.material=true; assert(ce_writing_filter_matches(&f,"a.md",&info));
    f.material_mode=CE_MATERIAL_EXCLUDE; assert(!ce_writing_filter_matches(&f,"a.md",&info));
    f.material_mode=CE_MATERIAL_ANY; f.status=3; assert(!ce_writing_filter_matches(&f,"a.md",&info));
    info.status=2; assert(ce_writing_filter_matches(&f,"a.md",&info));
    f.status=1; assert(!ce_writing_filter_matches(&f,"a.md",&info)); info.status=0; assert(ce_writing_filter_matches(&f,"a.md",&info));
    f.status=0; memcpy(f.folder,"书",sizeof "书"); assert(!ce_writing_filter_matches(&f,"a.md",&info));
    *f.folder=0; memcpy(f.exclude_tags,"#中文",sizeof "#中文"); assert(!ce_writing_filter_matches(&f,"a.md",&info));
    *f.exclude_tags=0; memcpy(f.include_tags,"research,absent",sizeof "research,absent"); assert(!ce_writing_filter_matches(&f,"a.md",&info));
}
static void test_groups_and_order(CeWritingStore *s,const char *root) {
    CeArticleInfo sheet={0};
    assert(ce_writing_article_get(s,"b.md",&sheet) && !sheet.order && sheet.pinned);
    assert(ce_writing_folder_add(s,"A/B!/leaf") && ce_writing_folder_add(s,"A/B/C"));
    memcpy(sheet.folder,"书稿/第一部/第一章",sizeof "书稿/第一部/第一章"); sheet.order=1000000;
    assert(ce_writing_article_set(s,"b.md",&sheet) && ce_writing_folder_add(s,sheet.folder));
    const char *ordered[]={"A","A/B","A/B/C","A/B!","A/B!/leaf","A B","A!","Z","书稿","书稿/第一部","书稿/第一部/第一章"};
    assert(ce_writing_folder_count(s)==sizeof ordered/sizeof *ordered);
    for(size_t i=0;i<sizeof ordered/sizeof *ordered;i++) assert(!strcmp(ordered[i],ce_writing_folder_at(s,i)));
    assert(ce_writing_folder_add(s,"1/2/3/4/5/6/7/8"));
    char limit[257]; memset(limit,'x',255); limit[255]=0; assert(ce_writing_folder_add(s,limit));
    limit[255]='x'; limit[256]=0;
    char *original=contents(s,"catalog.json");
    size_t groups=ce_writing_folder_count(s);
    const char *bad[]={"A/../B",".","..","./A","A/.","A/..","A\\B","/A","A/","A//B","1/2/3/4/5/6/7/8/9","A/\nB","A\177",limit};
    for(size_t i=0;i<sizeof bad/sizeof *bad;i++) {
        assert(!ce_writing_folder_add(s,bad[i]));
        if(strlen(bad[i])<sizeof sheet.folder) {
            assert(strlen(bad[i])<sizeof sheet.folder); memcpy(sheet.folder,bad[i],strlen(bad[i])+1); assert(!ce_writing_article_set(s,"b.md",&sheet));
        }
    }
    assert(!ce_writing_folder_add(s,"") && ce_writing_folder_count(s)==groups);
    unchanged(s,"catalog.json",original); free(original);
    assert(ce_writing_article_get(s,"b.md",&sheet) && !strcmp(sheet.folder,"书稿/第一部/第一章") && sheet.order==1000000);

    CeGroupGoal goal={1,1,2,INT64_C(9007199254740991)},read={0};
    assert(ce_writing_dashboard_goal_get(s,"A",&read) && read.goal==2 && !read.goal_unit);
    assert(!ce_writing_dashboard_goal_get(s,"A/B",&read) && read.goal==2);
    assert(ce_writing_dashboard_goal_set(s,"A",&goal) && ce_writing_dashboard_goal_set(s,"新稿/序章",&goal));
    ce_writing_store_close(s); assert(ce_writing_store_open(s,root));
    assert(ce_writing_dashboard_goal_get(s,"新稿/序章",&read) && read.goal==1 && read.goal_unit==1 && read.goal_mode==2 && read.goal_deadline==goal.goal_deadline);
    assert(ce_writing_folder_count(s)==groups+2);
    original=contents(s,"catalog.json"); assert(strstr(original,"\"goalExtra\":{\"x\":true}"));
    assert(!ce_writing_dashboard_goal_set(s,"",&goal) && !ce_writing_dashboard_goal_set(s,"A//B",&goal));
    for(int i=0;i<5;i++) {
        CeGroupGoal invalid=goal;
        if(i==0) invalid.goal=10000001;
        if(i==1) invalid.goal_unit=3;
        if(i==2) invalid.goal_mode=3;
        if(i==3) invalid.goal_deadline=-1;
        if(i==4) invalid.goal_deadline=INT64_MAX;
        assert(!ce_writing_dashboard_goal_set(s,"新稿/序章",&invalid));
    }
    unchanged(s,"catalog.json",original); free(original);
    const char *bad_goals[]={"null","[]","{\"A/..\":{\"goal\":1}}","{\"\":{\"goal\":2}}","{\"A\":true}","{\"A\":{}}",
        "{\"A\":{\"goal\":1.5}}","{\"A\":{\"goal\":1,\"goalUnit\":3}}","{\"A\":{\"goal\":1,\"goalMode\":false}}",
        "{\"A\":{\"goal\":1,\"goalDeadline\":-1}}"};
    for(size_t i=0;i<sizeof bad_goals/sizeof *bad_goals;i++) {
        char json[256]; snprintf(json,sizeof json,"{\"version\":1,\"folders\":[],\"articles\":{},\"groupGoals\":%s}",bad_goals[i]);
        assert(!ce_writing_validate_sidecar(".notelab-writing/catalog.json",json,strlen(json),NULL,0));
    }

    const char *names[]={"b.md","新.md","a.md"};
    assert(ce_writing_article_reorder(s,names,3));
    ce_writing_store_close(s); assert(ce_writing_store_open(s,root));
    for(size_t i=0;i<3;i++) assert(ce_writing_article_get(s,names[i],&sheet) && sheet.order==(int32_t)i+1);
    assert(ce_writing_article_get(s,"hidden.md",&sheet) && sheet.order==-1000000);
    assert(ce_writing_article_get(s,"b.md",&sheet) && sheet.pinned && !strcmp(sheet.folder,"书稿/第一部/第一章"));
    original=contents(s,"catalog.json");
    assert(strstr(original,"\"future\":4503599627370501") && strstr(original,"\"extension\":[true,1]"));
    const char *dup[]={"a.md","b.md","a.md"},*invalid[]={"a.md","/outside.md"};
    assert(!ce_writing_article_reorder(s,dup,3) && !ce_writing_article_reorder(s,invalid,2));
    assert(!ce_writing_article_reorder(s,NULL,1) && !ce_writing_article_reorder(s,names,1000001));
    assert(ce_writing_article_reorder(s,NULL,0));
    /* A failed replacement must also keep the live catalog's order. */
    note_store_destroy(&s->catalog_store);
    assert(!ce_writing_article_reorder(s,&names[1],2));
    assert(ce_writing_article_get(s,"新.md",&sheet) && sheet.order==2);
    char path[1200]; snprintf(path,sizeof path,"%s/.notelab-writing",root);
    assert(note_store_init(&s->catalog_store,path)==NOTE_OK);
    unchanged(s,"catalog.json",original); free(original);
}

static void test_smart_filters(CeWritingStore *s) {
    CeSmartFilter f={.name="审稿",.folder="书稿/第一部",.include_tags="#中文;Red",.exclude_tags="Archived",
                     .status=2,.material_mode=CE_MATERIAL_EXCLUDE,.keyword="灯塔"},read={.name="sentinel"};
    assert(!ce_writing_filter_count(s) && !ce_writing_filter_get(s,0,&read) && !strcmp(read.name,"sentinel"));
    char *missing=NULL; size_t size=0;
    assert(note_store_read(&s->catalog_store,"filters.json",&missing,&size)==NOTE_NOT_FOUND);
    assert(ce_writing_smart_filter_save(s,&f) && ce_writing_filter_count(s)==1 && ce_writing_filter_get(s,0,&read));
    assert(!strcmp(read.name,f.name) && !strcmp(read.folder,f.folder) && !strcmp(read.include_tags,f.include_tags) &&
           !strcmp(read.exclude_tags,f.exclude_tags) && read.status==2 && read.material_mode==1 && !strcmp(read.keyword,f.keyword));
    put(s,"filters.json","{\"version\":1,\"extra\":{\"n\":4503599627370501},\"filters\":[{\"name\":\"审稿\",\"Future\":[1,2],\"Status\":\"private\"}]}");
    assert(ce_writing_filter_get(s,0,&read) && !*read.folder && !read.status && !read.material_mode && !*read.keyword);
    assert(ce_writing_smart_filter_save(s,&f));
    CeSmartFilter other={.name="素材",.material_mode=CE_MATERIAL_ONLY};
    assert(ce_writing_smart_filter_save(s,&other) && ce_writing_filter_count(s)==2);
    memcpy(f.keyword,"Beacon",sizeof "Beacon"); f.status=3; assert(ce_writing_smart_filter_save(s,&f) && ce_writing_filter_count(s)==2);
    assert(ce_writing_filter_get(s,0,&read) && !strcmp(read.keyword,"Beacon") && read.status==3);
    assert(ce_writing_filter_get(s,1,&read) && !strcmp(read.name,"素材") && read.material_mode==2);
    assert(!ce_writing_filter_get(s,SIZE_MAX,&read) && !ce_writing_filter_get(s,2,&read) && !strcmp(read.name,"素材"));
    assert(ce_writing_filter_delete(s,"素材") && !ce_writing_filter_delete(s,"素材") && ce_writing_filter_count(s)==1);
    char *original=contents(s,"filters.json");
    assert(strstr(original,"\"extra\":{\"n\":4503599627370501}") && strstr(original,"\"Future\":[1,2]") && strstr(original,"\"Status\":\"private\""));
    for(int i=0;i<8;i++) {
        CeSmartFilter bad=f;
        switch(i) {
        case 0: *bad.name=0; break;
        case 1: memset(bad.name,'n',sizeof bad.name); break;
        case 2: memcpy(bad.folder,"A/..",sizeof "A/.."); break;
        case 3: bad.status=4; break;
        case 4: bad.material_mode=3; break;
        case 5: memcpy(bad.include_tags,"bad\nlabel",sizeof "bad\nlabel"); break;
        case 6: memset(bad.exclude_tags,'x',sizeof bad.exclude_tags); break;
        default: memcpy(bad.keyword,"\xc0\xaf",sizeof "\xc0\xaf"); break;
        }
        assert(!ce_writing_smart_filter_save(s,&bad));
    }
    unchanged(s,"filters.json",original);
    const char *invalid[]={"{bad","[]","{\"version\":2,\"filters\":[]}","{\"filters\":[]}","{\"version\":1,\"filters\":{}}",
        "{\"version\":1,\"filters\":[{\"name\":\"x\"},{\"name\":\"x\"}]}","{\"version\":1,\"filters\":[{}]}",
        "{\"version\":1,\"filters\":[{\"name\":\"x\",\"folder\":\"A//B\"}]}",
        "{\"version\":1,\"filters\":[{\"name\":\"x\",\"status\":0,\"status\":0}]}",
        "{\"version\":1,\"filters\":[{\"name\":\"x\",\"status\":2.5}]}","{\"version\":1,\"filters\":[{\"name\":\"x\",\"materialMode\":3}]}",
        "{\"version\":1,\"filters\":[{\"name\":\"x\",\"keyword\":\"\\u0000\"}]}","{\"version\":1,\"filters\":[{\"name\":\"x\",\"includeTags\":[]}]}",
        "{\"version\":1,\"filters\":[{\"name\":\"x\",\"excludeTags\":false}]}"};
    for(size_t i=0;i<sizeof invalid/sizeof *invalid;i++) {
        put(s,"filters.json",invalid[i]);
        assert(!ce_writing_filter_count(s) && !ce_writing_filter_get(s,0,&read) && !strcmp(read.name,"素材"));
        assert(!ce_writing_smart_filter_save(s,&f) && !ce_writing_filter_delete(s,f.name));
        unchanged(s,"filters.json",invalid[i]);
    }
    const char *prefix="{\"version\":1,\"filters\":[{\"name\":\"old\"}],\"padding\":\"";
    size_t limit=256u*1024u,start=strlen(prefix);
    char *padded=malloc(limit+2); assert(padded); memcpy(padded,prefix,start);
    memset(padded+start,'x',limit-start-2); memcpy(padded+limit-2,"\"}",3); put(s,"filters.json",padded);
    assert(ce_writing_filter_count(s)==1 && !ce_writing_smart_filter_save(s,&f)); unchanged(s,"filters.json",padded);
    padded[limit]=' '; padded[limit+1]=0; put(s,"filters.json",padded);
    assert(!ce_writing_filter_count(s) && !ce_writing_smart_filter_save(s,&f) && !ce_writing_filter_delete(s,"old"));
    unchanged(s,"filters.json",padded); free(padded);
    put(s,"filters.json",original); free(original);
    assert(ce_writing_filter_delete(s,"审稿") && !ce_writing_filter_count(s));
    original=contents(s,"filters.json"); assert(strstr(original,"\"extra\":{\"n\":4503599627370501}")); free(original);
}
static bool organization_edit(CeWritingStore *s,unsigned kind) {
    if(kind==0) { CeGroupGoal goal={500,2,1,1234}; return ce_writing_dashboard_goal_set(s,"Fault/Test",&goal); }
    if(kind==1) { const char *names[]={"b.md","new.md"}; return ce_writing_article_reorder(s,names,2); }
    CeSmartFilter f={.name="existing",.keyword="changed"};
    return kind==2?ce_writing_smart_filter_save(s,&f):ce_writing_filter_delete(s,f.name);
}
static void test_organization_allocations(CeWritingStore *s,const char *root) {
    put(s,"filters.json","{\"version\":1,\"filters\":[{\"name\":\"existing\",\"extra\":1}]}");
    for(unsigned kind=0;kind<4;kind++) {
        const char *file=kind<2?"catalog.json":"filters.json";
        char *original=contents(s,file);
        fault_begin(0);
        assert(organization_edit(s,kind));
        size_t calls=fault_end(); assert(calls>10);
        put(s,file,original);
        ce_writing_store_close(s); assert(ce_writing_store_open(s,root));
        size_t live=fault_live,bytes=fault_bytes;
        for(size_t i=1;i<=calls;i++) {
            fault_begin(i);
            bool ok=organization_edit(s,kind);
            fault_end(); assert(!ok && fault_live==live && fault_bytes==bytes);
            unchanged(s,file,original);
        }
        CeGroupGoal goal; CeArticleInfo sheet; CeSmartFilter f;
        assert(!ce_writing_dashboard_goal_get(s,"Fault/Test",&goal));
        assert(ce_writing_article_get(s,"b.md",&sheet) && !sheet.order);
        assert(ce_writing_filter_get(s,0,&f) && !*f.keyword);
        free(original);
    }
    assert(note_store_delete(&s->catalog_store,"filters.json")==NOTE_OK);
}
static void test_organization(const char *base) {
    test_tag_and_filter_matching();
    char root[1024],path[1200]; snprintf(root,sizeof root,"%s/organization",base);
    snprintf(path,sizeof path,"%s/.notelab-writing",root);
    NoteStore files={0}; assert(note_store_init(&files,path)==NOTE_OK); clear(&files);
    const char *seed="{\"version\":1,\"folders\":[\"Z\",\"A!\",\"A\",\"A\",\"A B\"],\"extension\":[true,1],"
        "\"articles\":{\"b.md\":{\"pinned\":true,\"future\":4503599627370501},\"hidden.md\":{\"order\":-1000000}},"
        "\"groupGoals\":{\"A\":{\"goal\":2,\"goalExtra\":{\"x\":true}}}}";
    assert(note_store_create(&files,"catalog.json",seed,strlen(seed))==NOTE_OK); note_store_destroy(&files);
    CeWritingStore s={0}; assert(ce_writing_store_open(&s,root)); unchanged(&s,"catalog.json",seed);
    test_organization_allocations(&s,root);
    test_groups_and_order(&s,root);
    test_smart_filters(&s);
    ce_writing_store_close(&s);
}
int main(int argc,char **argv) {
    fault_install_json_hooks();
#ifdef _MSC_VER
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
#endif
#ifdef _WIN32
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE); _CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
#endif
    assert(argc==2); NoteStore notes={0}; assert(note_store_init(&notes,argv[1])==NOTE_OK);
    test_organization(argv[1]);
    /* Reset our CTest sidecars before opening, even after an interrupted
     * corruption or fault-injection test. */
    char path[1024]; snprintf(path,sizeof path,"%s/.notelab-writing",argv[1]);
    NoteStore fixture={0}; assert(note_store_init(&fixture,path)==NOTE_OK);
    clear(&fixture);
    const char *seed="{\"version\":1,\"folders\":[],\"articles\":{\"文章.json\":{\"pinned\":true,\"goal\":6,"
        "\"Material\":\"legacy extension\"}},\"unknownRoot\":{\"nested\":[true,2]}}";
    assert(note_store_create(&fixture,"catalog.json",seed,strlen(seed))==NOTE_OK);
    note_store_destroy(&fixture);
    CeWritingStore store={0}; assert(ce_writing_store_open(&store,argv[1]));
    clear(&notes); clear(&store.versions); clear(&store.trash);
    CeArticleInfo info={.folder="博客文章",.tags="写作, C语言",.pinned=true,.status=1,.goal=1200},read={0};
    assert(ce_writing_article_get(&store,"文章.json",&read) && read.goal==6 && read.pinned);
    assert(!*read.synopsis && !read.material && !read.goal_unit && !read.goal_mode && !read.goal_deadline);
    memcpy(info.synopsis,"大纲 · café\nSecond line 🙂",sizeof "大纲 · café\nSecond line 🙂"); info.material=true;
    info.goal_unit=2; info.goal_mode=1; info.goal_deadline=INT64_C(9007199254740991);
    assert(ce_writing_article_set(&store,"文章.json",&info)); assert(ce_writing_article_get(&store,"文章.json",&read));
    assert(!strcmp(info.folder,read.folder)&&read.pinned&&read.status==1&&read.goal==1200&&!read.goal_words);
    assert(ce_writing_folder_add(&store,"空文件夹")); assert(ce_writing_folder_count(&store)>=2);
    char *catalog=NULL;size_t bytes=0;
    ce_writing_store_close(&store);assert(ce_writing_store_open(&store,argv[1]));info.goal=2400;assert(ce_writing_article_set(&store,"文章.json",&info));
    assert(ce_writing_article_get(&store,"文章.json",&read) && !strcmp(read.synopsis,info.synopsis) && read.material &&
           read.goal_unit==2 && read.goal_mode==1 && read.goal_deadline==info.goal_deadline);
    assert(note_store_read(&store.catalog_store,"catalog.json",&catalog,&bytes)==NOTE_OK);
    assert(strstr(catalog,"\"unknownRoot\":{\"nested\":[true,2]}")&&strstr(catalog,"\"Material\":\"legacy extension\""));free(catalog);
    test_invalid_article(&store,&info);
    test_preferences(&store);
    test_sessions(&store);
    test_sidecar_limit(&store,false); test_sidecar_limit(&store,true);
    test_metadata_allocations(&store);
    info.goal=1200; info.goal_unit=0; info.material=false; info.synopsis[0]=0;
    assert(ce_writing_article_set(&store,"文章.json",&info));
    assert(note_store_read(&store.catalog_store,"catalog.json",&catalog,&bytes)==NOTE_OK);
    cJSON *json=cJSON_Parse(catalog);free(catalog);assert(json);
    cJSON *item=cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(json,"articles"),"文章.json");
    cJSON_DeleteItemFromObjectCaseSensitive(item,"goalUnit"); /* Legacy numeric-only goal. */
    cJSON *articles=cJSON_GetObjectItemCaseSensitive(json,"articles");
    cJSON_DeleteItemFromObjectCaseSensitive(articles,"legacy-goal.json");
    cJSON *word_goal=cJSON_AddObjectToObject(articles,"word-goal.json");
    assert(word_goal && cJSON_AddStringToObject(word_goal,"goalUnit","words") && cJSON_AddNumberToObject(word_goal,"goal",16));
    cJSON *legacy=cJSON_AddObjectToObject(articles,"legacy-goal.json");
    assert(legacy && cJSON_AddNumberToObject(legacy,"goal",14));
    cJSON *old_material=cJSON_AddObjectToObject(legacy,"material");
    assert(old_material && cJSON_AddStringToObject(old_material,"legacy","research"));
    cJSON *old_unit=cJSON_AddObjectToObject(legacy,"goalUnit");
    assert(old_unit && cJSON_AddStringToObject(old_unit,"custom","sentences"));
    assert(cJSON_AddStringToObject(item,"future","保留"));
    cJSON_DeleteItemFromObjectCaseSensitive(item,"synopsis");
    cJSON *legacy_synopsis=cJSON_AddObjectToObject(item,"synopsis");
    assert(legacy_synopsis && cJSON_AddStringToObject(legacy_synopsis,"privateDraft","old format"));
    assert(cJSON_AddNumberToObject(item,"futureNumber",4503599627370501.0));
    catalog=ce_csl_json_print_exact(json);cJSON_Delete(json);assert(catalog);
    assert(note_store_save(&store.catalog_store,"catalog.json",catalog,strlen(catalog))==NOTE_OK);cJSON_free(catalog);
    ce_writing_store_close(&store);assert(ce_writing_store_open(&store,argv[1]));
    assert(ce_writing_article_get(&store,"文章.json",&read)&&read.goal==1200&&!read.goal_words);
    CeArticleInfo legacy_info;
    assert(ce_writing_article_get(&store,"word-goal.json",&legacy_info) && legacy_info.goal_words &&
           legacy_info.goal_unit==1 && legacy_info.goal==16);
    assert(ce_writing_article_get(&store,"legacy-goal.json",&legacy_info) && legacy_info.goal==14 && !legacy_info.goal_words && !legacy_info.material);
    legacy_info.pinned=true;
    assert(ce_writing_article_set(&store,"legacy-goal.json",&legacy_info));
    assert(note_store_read(&store.catalog_store,"catalog.json",&catalog,&bytes)==NOTE_OK);
    assert(strstr(catalog,"sentences") && strstr(catalog,"\"material\":{\"legacy\":\"research\"}")); free(catalog);
    legacy_info.goal_words=true;
    assert(ce_writing_article_set(&store,"legacy-goal.json",&legacy_info));
    assert(ce_writing_article_get(&store,"legacy-goal.json",&read) && read.goal_words && read.goal==14);
    legacy_info.material=true;
    assert(ce_writing_article_set(&store,"legacy-goal.json",&legacy_info));
    assert(ce_writing_article_get(&store,"legacy-goal.json",&read) && read.material);
    legacy_info.material=false;
    assert(ce_writing_article_set(&store,"legacy-goal.json",&legacy_info));
    assert(note_store_read(&store.catalog_store,"catalog.json",&catalog,&bytes)==NOTE_OK);
    assert(strstr(catalog,"\"material\":false") && !strstr(catalog,"\"legacy\":\"research\"")); free(catalog);
    info.goal=2400;info.goal_words=true;assert(ce_writing_article_set(&store,"文章.json",&info));
    assert(!*ce_writing_article_synopsis(&store,"文章.json"));
    assert(note_store_read(&store.catalog_store,"catalog.json",&catalog,&bytes)==NOTE_OK);
    item=cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(store.catalog,"articles"),"文章.json");
    const cJSON *word_unit=cJSON_GetObjectItemCaseSensitive(item,"goalUnit");
    assert(cJSON_IsString(word_unit) && !strcmp(word_unit->valuestring,"words"));
    assert(strstr(catalog,"\"synopsis\":{\"privateDraft\":\"old format\"}"));free(catalog);
    assert(note_store_read(&store.catalog_store,"catalog.json",&catalog,&bytes)==NOTE_OK);assert(strstr(catalog,"future")&&strstr(catalog,"保留")&&strstr(catalog,"4503599627370501"));free(catalog);
    test_synopsis(&store,"文章.json");
    test_catalog_validation(&store,argv[1]);
    assert(!strcmp(ce_writing_article_synopsis(&store,"文章.json"),"旁白视角 / POV 🙂"));
    const char *first="<p>original 中文🙂</p>",*second="<p>revised</p>";
    assert(note_store_create(&notes,"文章.json",first,strlen(first))==NOTE_OK);
    test_material(&store,&notes,argv[1],first);
    assert(ce_writing_snapshot(&store,"文章.json",first,10));assert(ce_writing_snapshot(&store,"文章.json",first,11));assert(ce_writing_snapshot(&store,"文章.json",second,20));
    CeArchiveList versions={0};assert(ce_writing_archive_list(&store,false,"文章.json",&versions)&&versions.count==2&&versions.entries[0].timestamp==20);
    char *name=NULL,*data=NULL;assert(ce_writing_archive_read(&store,false,versions.entries[1].id,&name,&data));assert(!strcmp(name,"文章.json")&&!strcmp(data,first));free(name);free(data);
    assert(ce_writing_trash_note(&store,&notes,"文章.json",30));assert(note_store_read(&notes,"文章.json",&data,&bytes)==NOTE_NOT_FOUND);
    CeArchiveList trash={0};assert(ce_writing_archive_list(&store,true,NULL,&trash)&&trash.count==1);
    assert(ce_writing_trash_restore(&store,&notes,trash.entries[0].id,NULL));assert(note_store_read(&notes,"文章.json",&data,&bytes)==NOTE_OK&&!strcmp(data,first));free(data);
    assert(!ce_writing_trash_restore(&store,&notes,trash.entries[0].id,NULL));assert(note_store_read(&notes,"文章.json",&data,&bytes)==NOTE_OK&&!strcmp(data,first));free(data);
    assert(ce_writing_trash_restore(&store,&notes,trash.entries[0].id,"恢复副本.json"));assert(ce_writing_article_get(&store,"恢复副本.json",&read)&&read.goal==2400&&read.goal_words&&read.pinned&&read.material);
    assert(read.goal_unit==1 && read.goal_mode==1 && read.goal_deadline==info.goal_deadline &&
           !strcmp(read.synopsis,"旁白视角 / POV 🙂"));
    test_material_backup(argv[1],first);
    test_restore_failures(&store,&notes,trash.entries[0].id,argv[1]);
    assert(!strcmp(ce_writing_article_synopsis(&store,"恢复副本.json"),"旁白视角 / POV 🙂"));
    test_archive_bounds(&store,&notes);
    note_store_destroy(&store.trash);assert(!ce_writing_trash_note(&store,&notes,"文章.json",40));
    assert(note_store_read(&notes,"文章.json",&data,&bytes)==NOTE_OK&&!strcmp(data,first));free(data);
    ce_writing_archive_list_free(&versions);ce_writing_archive_list_free(&trash);
    assert(note_store_save(&store.catalog_store,"catalog.json","{broken",7)==NOTE_OK);ce_writing_store_close(&store);
    assert(!ce_writing_store_open(&store,argv[1]));
    /* Restore only the intentionally corrupted fixture for repeatable runs. */
    assert(note_store_init(&fixture,path)==NOTE_OK);assert(note_store_delete(&fixture,"catalog.json")==NOTE_OK);note_store_destroy(&fixture);
    ce_writing_store_close(&store); note_store_destroy(&notes);
    assert(!fault_live && !fault_bytes); cJSON_InitHooks(NULL);
    puts("Writing catalog, snapshots, trash and failure preservation passed"); return 0;
}
