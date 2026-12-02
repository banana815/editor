#include "writing_store.h"
#include "workspace_backup.h"
#include "cJSON.h"
#include "csl_json.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <crtdbg.h>
#endif
static void clear(NoteStore *s) { NoteList list={0}; assert(note_store_list(s,&list)==NOTE_OK); for(size_t i=0;i<list.count;i++) assert(note_store_delete(s,list.names[i])==NOTE_OK); note_store_list_free(&list); }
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
    const char *fields[]={"\"folder\":3","\"tags\":null","\"pinned\":1","\"goal\":1.5","\"status\":\"draft\""};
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
int main(int argc,char **argv) {
#ifdef _WIN32
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE); _CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
#endif
    assert(argc==2); NoteStore notes={0}; assert(note_store_init(&notes,argv[1])==NOTE_OK);
    CeWritingStore store={0}; assert(ce_writing_store_open(&store,argv[1]));
    clear(&notes); clear(&store.versions); clear(&store.trash);
    CeArticleInfo info={0},read={0}; strcpy(info.folder,"博客文章"); strcpy(info.tags,"写作, C语言"); info.pinned=true; info.status=1; info.goal=1200;
    assert(ce_writing_article_set(&store,"文章.json",&info)); assert(ce_writing_article_get(&store,"文章.json",&read));
    assert(!strcmp(info.folder,read.folder)&&read.pinned&&read.status==1&&read.goal==1200&&!read.goal_words);
    assert(ce_writing_folder_add(&store,"空文件夹")); assert(ce_writing_folder_count(&store)>=2);
    char *catalog=NULL;size_t bytes=0;assert(note_store_read(&store.catalog_store,"catalog.json",&catalog,&bytes)==NOTE_OK);
    cJSON *json=cJSON_Parse(catalog);free(catalog);assert(json);
    cJSON *item=cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(json,"articles"),"文章.json");
    cJSON_DeleteItemFromObjectCaseSensitive(item,"goalUnit"); /* Legacy numeric-only goal. */
    cJSON *articles=cJSON_GetObjectItemCaseSensitive(json,"articles");
    cJSON_DeleteItemFromObjectCaseSensitive(articles,"legacy-goal.json");
    cJSON *legacy=cJSON_AddObjectToObject(articles,"legacy-goal.json");
    assert(legacy && cJSON_AddNumberToObject(legacy,"goal",14));
    cJSON *old_material=cJSON_AddObjectToObject(legacy,"material");
    assert(old_material && cJSON_AddStringToObject(old_material,"legacy","research"));
    cJSON *old_unit=cJSON_AddObjectToObject(legacy,"goalUnit");
    assert(old_unit && cJSON_AddStringToObject(old_unit,"custom","sentences"));
    assert(cJSON_AddStringToObject(item,"future","保留"));
    cJSON *legacy_synopsis=cJSON_AddObjectToObject(item,"synopsis");
    assert(legacy_synopsis && cJSON_AddStringToObject(legacy_synopsis,"privateDraft","old format"));
    assert(cJSON_AddNumberToObject(item,"futureNumber",4503599627370501.0));
    catalog=ce_csl_json_print_exact(json);cJSON_Delete(json);assert(catalog);
    assert(note_store_save(&store.catalog_store,"catalog.json",catalog,strlen(catalog))==NOTE_OK);cJSON_free(catalog);
    ce_writing_store_close(&store);assert(ce_writing_store_open(&store,argv[1]));
    assert(ce_writing_article_get(&store,"文章.json",&read)&&read.goal==1200&&!read.goal_words);
    CeArticleInfo legacy_info;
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
    assert(strstr(catalog,"\"synopsis\":{\"privateDraft\":\"old format\"}"));free(catalog);
    assert(note_store_read(&store.catalog_store,"catalog.json",&catalog,&bytes)==NOTE_OK);assert(strstr(catalog,"future")&&strstr(catalog,"保留")&&strstr(catalog,"4503599627370501"));free(catalog);
    test_synopsis(&store,"文章.json");
    test_catalog_validation(&store,argv[1]);
    assert(!strcmp(ce_writing_article_synopsis(&store,"文章.json"),"旁白视角 / POV 🙂"));
    strcpy(info.folder,"../bad");assert(!ce_writing_article_set(&store,"文章.json",&info));assert(ce_writing_article_get(&store,"文章.json",&read)&&read.goal==2400);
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
    char path[1024];snprintf(path,sizeof path,"%s/.notelab-writing",argv[1]);NoteStore cleanup={0};assert(note_store_init(&cleanup,path)==NOTE_OK);assert(note_store_delete(&cleanup,"catalog.json")==NOTE_OK);note_store_destroy(&cleanup);
    ce_writing_store_close(&store);note_store_destroy(&notes);puts("Writing catalog, snapshots, trash and failure preservation passed");return 0;
}
