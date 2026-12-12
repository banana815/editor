#include "writing_store.h"
#include "workspace_backup.h"
#include "cJSON.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *catalog(NoteStore *store) {
    char *data=NULL; size_t length=0;
    assert(note_store_read(store,"catalog.json",&data,&length)==NOTE_OK); return data;
}
static void original(NoteStore *store,const char *before) {
    char *now=catalog(store); assert(!strcmp(before,now)); free(now);
}
static size_t allocations_left;
static void *limit_allocations(size_t bytes) {
    if(!allocations_left) return NULL;
    allocations_left--;
    return malloc(bytes);
}
static void check_allocation_failure(CeWritingStore *s,NoteStore *side,const CeWritingFilter *filter,const char *before) {
    /* The first failure interrupts the catalog clone. The second occurs
     * partway through the same operation with a partially allocated tree. */
    for(size_t budget=0;budget<=8;budget+=8) {
        allocations_left=budget;
        cJSON_Hooks hooks={limit_allocations,free}; cJSON_InitHooks(&hooks);
        bool ok=ce_writing_filter_save(s,"Research",filter,true);
        cJSON_InitHooks(NULL);
        assert(!ok); original(side,before);
    }
}
static void check_saved(const CeWritingFilterList *list) {
    assert(list->count==3 && list->skipped==3);
    const CeSavedFilter *a=list->entries;
    assert(!strcmp(a[0].name,"All") && !*a[0].filter.folder && !a[0].filter.status);
    assert(!strcmp(a[1].name,"Research") && !strcmp(a[1].filter.folder,"研究") &&
           !strcmp(a[1].filter.tag,"field") && a[1].filter.material==2 && a[1].filter.status==2);
    assert(!strcmp(a[2].name,"research") && !strcmp(a[2].filter.tag,"Next"));
}
static void backup_roundtrip(const char *root,const char *before) {
    unsigned char *zip=NULL; size_t size=0;
    char error[256],*relative=NULL,*staged=NULL;
    assert(ce_workspace_backup(root,&zip,&size,error,sizeof error));
    assert(ce_workspace_restore_stage(root,zip,size,&relative,&staged,error,sizeof error));
    CeWritingStore restored={0}; CeWritingFilterList list={0};
    assert(ce_writing_store_open(&restored,staged) && ce_writing_filters_list(&restored,&list));
    check_saved(&list); original(&restored.catalog_store,before);
    CeArticleInfo info;
    assert(ce_writing_article_get(&restored,"new-draft.json",&info) && info.status==1 && info.material);
    ce_writing_filters_free(&list); ce_writing_store_close(&restored);
    free(relative); free(staged); free(zip);
}
int main(int argc,char **argv) {
    assert(argc==2);
    NoteStore notes={0},side={0};
    char path[2048]; snprintf(path,sizeof path,"%s/.notelab-writing",argv[1]);
    assert(note_store_init(&notes,argv[1])==NOTE_OK && note_store_init(&side,path)==NOTE_OK);
    const char fixture[]="{\"version\":1,\"articles\":{},\"folders\":[],\"private\":1.0000000000000002,"
        "\"savedFilters\":{\"Research\":{\"version\":1,\"folder\":\"\",\"tag\":\"\",\"status\":0,\"material\":0,\"extra\":[42]},"
        "\"future\":{\"version\":2,\"opaque\":true},\"raw\":17,\"   \":{\"version\":1,\"folder\":\"\",\"tag\":\"\",\"status\":0,\"material\":0}}}";
    assert(note_store_upsert(&side,"catalog.json",fixture,sizeof fixture-1)==NOTE_OK);
    CeWritingStore s={0}; CeWritingFilterList list={0};
    assert(ce_writing_store_open(&s,argv[1]) && ce_writing_filters_list(&s,&list));
    assert(list.count==1 && list.skipped==3 && !strcmp(list.entries[0].name,"Research"));
    CeWritingFilter filtered={.folder="研究",.tag="field",.status=2,.material=2};
    check_allocation_failure(&s,&side,&filtered,fixture);
    assert(!ce_writing_filter_save(&s,"Research",&filtered,false) && !ce_writing_filter_save(&s,"missing",&filtered,true));
    assert(!ce_writing_filter_save(&s,"future",&filtered,true) && !ce_writing_filter_remove(&s,"future"));
    assert(!ce_writing_filter_save(&s,"raw",&filtered,true) && !ce_writing_filter_remove(&s,"missing"));
    assert(!ce_writing_filter_save(&s,"",&filtered,false) && !ce_writing_filter_save(&s,"　  ",&filtered,false));
    assert(!ce_writing_filter_save(&s,"line\nbreak",&filtered,false) &&
           !ce_writing_filter_save(&s,"x\xc2\x85",&filtered,false) && !ce_writing_filter_save(&s,"bad\xff",&filtered,false));
    char long_name[98]; memset(long_name,'x',sizeof long_name-1); long_name[97]=0;
    assert(!ce_writing_filter_save(&s,long_name,&filtered,false));
    CeWritingFilter invalid=filtered; memset(invalid.folder,'x',sizeof invalid.folder);
    assert(!ce_writing_filter_save(&s,"x",&invalid,false));
    invalid=filtered; invalid.status=4; assert(!ce_writing_filter_save(&s,"x",&invalid,false));
    invalid=filtered; invalid.material=3; assert(!ce_writing_filter_save(&s,"x",&invalid,false));
    invalid=filtered; strcpy(invalid.tag,"\xff"); assert(!ce_writing_filter_save(&s,"x",&invalid,false));
    invalid=filtered; strcpy(invalid.folder,"../x"); assert(!ce_writing_filter_save(&s,"x",&invalid,false));
    original(&side,fixture);
    long_name[96]=0;
    assert(ce_writing_filter_save(&s,long_name,&filtered,false) && ce_writing_filter_remove(&s,long_name));
    CeWritingFilter all={0},next={.tag="Next"};
    assert(ce_writing_filter_save(&s,"research",&next,false) && ce_writing_filter_save(&s,"All",&all,false));
    assert(ce_writing_filter_save(&s,list.entries[0].name,&filtered,true));
    ce_writing_store_close(&s); assert(ce_writing_store_open(&s,argv[1]));
    assert(!*list.entries[0].filter.folder && !strcmp(list.entries[0].name,"Research"));
    assert(ce_writing_filters_list(&s,&list)); check_saved(&list);
    /* A later draft and its metadata live outside the saved predicate. */
    const char doc[]="{\"type\":\"doc\",\"content\":[]}";
    assert(note_store_upsert(&notes,"new-draft.json",doc,sizeof doc-1)==NOTE_OK);
    CeArticleInfo info={.folder="研究",.tags="field, draft",.status=1,.material=true};
    assert(ce_writing_article_set(&s,"new-draft.json",&info) && ce_writing_filters_list(&s,&list)); check_saved(&list);
    char *before=catalog(&side);
    assert(strstr(before,"\"extra\":[42]") && strstr(before,"\"private\":1.0000000000000002") && strstr(before,"\"opaque\":true"));
    backup_roundtrip(argv[1],before);
    note_store_destroy(&s.catalog_store);
    assert(!ce_writing_filter_save(&s,"Research",&next,true) && !ce_writing_filter_remove(&s,"Research"));
    assert(ce_writing_filters_list(&s,&list)); check_saved(&list); original(&side,before); free(before);
    ce_writing_store_close(&s); assert(ce_writing_store_open(&s,argv[1]));
    assert(ce_writing_filter_remove(&s,list.entries[1].name) && ce_writing_filters_list(&s,&list));
    assert(list.count==2 && list.skipped==3 && !strcmp(list.entries[1].name,"research"));
    ce_writing_store_close(&s);
    const char unknown[]="{\"version\":1,\"articles\":{},\"folders\":[],\"savedFilters\":[\"legacy container\"]}";
    assert(note_store_upsert(&side,"catalog.json",unknown,sizeof unknown-1)==NOTE_OK && ce_writing_store_open(&s,argv[1]));
    CeSavedFilter *old=list.entries;
    assert(!ce_writing_filters_list(&s,&list) && list.entries==old && list.count==2);
    assert(!ce_writing_filter_save(&s,"new",&all,false) && !ce_writing_filter_remove(&s,"new")); original(&side,unknown);
    assert(ce_writing_article_set(&s,"new-draft.json",&info));
    char *after=catalog(&side); assert(strstr(after,"\"savedFilters\":[\"legacy container\"]")); free(after);
    ce_writing_store_close(&s);
    const char legacy[]="{\"version\":1,\"articles\":{},\"folders\":[]}";
    assert(note_store_upsert(&side,"catalog.json",legacy,sizeof legacy-1)==NOTE_OK && ce_writing_store_open(&s,argv[1]));
    assert(ce_writing_filters_list(&s,&list) && !list.count && !list.skipped); original(&side,legacy);
    assert(ce_writing_filter_save(&s,"a",&all,false) && ce_writing_filter_remove(&s,"a")); original(&side,legacy);
    CeWritingFilter nested={.smart={.folder="书稿",.include_tags="首页",.exclude_tags="旧",
                                         .keyword="abc",.status=2,.material_mode=CE_MATERIAL_EXCLUDE}};
    assert(ce_writing_filter_save(&s,"嵌套",&nested,false));
    ce_writing_store_close(&s); assert(ce_writing_store_open(&s,argv[1]));
    assert(ce_writing_filters_list(&s,&list) && list.count==1 && !list.skipped);
    CeArticleInfo chapter={.folder="书稿/上",.tags="首页",.status=1};
    assert(ce_writing_filter_matches(&list.entries[0].filter.smart,"abc.md",&chapter));
    chapter.material=true;
    assert(!ce_writing_filter_matches(&list.entries[0].filter.smart,"abc.md",&chapter));
    assert(ce_writing_filter_save(&s,"嵌套",&all,true));
    assert(ce_writing_filters_list(&s,&list) && list.count==1 && !*list.entries[0].filter.smart.folder);
    ce_writing_filters_free(&list); ce_writing_filters_free(&list);
    ce_writing_store_close(&s); note_store_destroy(&side); note_store_destroy(&notes);
    puts("Named filter criteria, guarded updates, skipped formats, rollback and full backup passed");
    return 0;
}
