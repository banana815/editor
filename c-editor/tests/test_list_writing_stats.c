#include "list_writing_stats.h"
#include "document.h"
#include <cJSON.h>
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void seed(NoteStore *s,const char *name,const char *text) {
    assert(note_store_upsert(s,name,text,strlen(text))==NOTE_OK);
}

static void check_totals(const CeStatsTotals *t,uint64_t articles,uint64_t skipped,uint64_t chars,
                         uint64_t words,uint64_t paragraphs,uint64_t minutes) {
    assert(t && t->articles==articles && t->skipped==skipped && t->characters==chars &&
           t->words==words && t->paragraphs==paragraphs && t->reading_minutes==minutes);
}
static void test_freeze_and_skip(NoteStore *store) {
    CeListStatsScan scan={0};
    char error[256],active_name[]="active.md";
    seed(store,"active.md","old disk copy with five words");
    seed(store,"bad.json","{bad");
    const char binary[]="ignore\0binary";
    assert(note_store_upsert(store,"binary.txt",binary,sizeof binary-1)==NOTE_OK);
    seed(store,"resource.md","<h2>甲</h2><p>雨 天</p>");
    seed(store,"draft.json","{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"x\"}]}]}");
    seed(store,"empty.txt","  \n ");
    CeWritingStats live=ce_writing_stats("live\n风",strlen("live\n风"));
    CeStatsArticle input[]={{"missing.md",true},{active_name,false},{"bad.json",false},{"binary.txt",true},
                            {"resource.md",true},{"draft.json",false},{"empty.txt",false}};
    assert(ce_list_stats_start(&scan,input,7,active_name,&live,error,sizeof error));
    assert(!ce_list_stats_result(&scan) && !scan.processed && scan.count==7);
    active_name[0]='x'; input[4].material=false; live.words=99;
    /* Input can be released or mutated after starting. Disk contents for a
     * future row are read on its own step, while the active stats stay frozen. */
    for(size_t i=0;i<7;i++) {
        CeStatsStep step=ce_list_stats_step(&scan,store,error,sizeof error);
        assert(step==(i==6?CE_STATS_DONE:CE_STATS_MORE) && scan.processed==i+1);
        if(i<6) assert(!ce_list_stats_result(&scan));
        if(i==4) seed(store,"draft.json","{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"hi there\"}]}]}");
    }
    const CeListStatsReport *report=ce_list_stats_result(&scan);
    assert(report);
    check_totals(&report->manuscripts,3,1,12,4,3,1);
    check_totals(&report->materials,1,2,3,3,2,1);
    check_totals(ce_list_stats_totals(report,true),4,3,15,7,5,1);
    assert(!strcmp(report->all.first_skipped,"missing.md") && report->all.first_skip_reason==CE_STATS_UNREADABLE);
    const CeStatsTotals *writing=ce_list_stats_totals(report,false);
    assert(writing==&report->manuscripts && !strcmp(writing->first_skipped,"bad.json") &&
           writing->first_skip_reason==CE_STATS_INVALID);
    assert(ce_list_stats_step(&scan,NULL,error,sizeof error)==CE_STATS_DONE && scan.processed==scan.count);
    const CeStatsArticle binary_row={"binary.txt",false};
    assert(ce_list_stats_start(&scan,&binary_row,1,NULL,NULL,error,sizeof error));
    assert(ce_list_stats_step(&scan,store,error,sizeof error)==CE_STATS_DONE);
    assert(ce_list_stats_result(&scan)->all.first_skip_reason==CE_STATS_BINARY);
    ce_list_stats_cancel(&scan); ce_list_stats_cancel(&scan);
    assert(!ce_list_stats_result(&scan) && !ce_list_stats_totals(NULL,true) && !scan.count);
}

static void test_limits(NoteStore *store) {
    char error[256];
    CeListStatsScan scan={0};
    CeStatsArticle rows[]={{"live.md",true},{"two.md",false}};
    CeWritingStats active={.words=UINT32_MAX,.characters=UINT32_MAX,.paragraphs=UINT32_MAX};
    seed(store,"two.md","甲\n乙");
    assert(ce_list_stats_start(&scan,rows,2,rows[0].name,&active,error,sizeof error));
    assert(ce_list_stats_step(&scan,NULL,error,sizeof error)==CE_STATS_MORE);
    assert(ce_list_stats_step(&scan,store,error,sizeof error)==CE_STATS_DONE);
    uint64_t total=(uint64_t)UINT32_MAX+2;
    check_totals(ce_list_stats_totals(ce_list_stats_result(&scan),true),2,0,total,total,total,total/200+(total%200!=0));
    active.words=198; active.characters=0; active.paragraphs=0;
    assert(ce_list_stats_start(&scan,rows,2,rows[0].name,&active,error,sizeof error) &&
        ce_list_stats_step(&scan,NULL,error,sizeof error)==CE_STATS_MORE &&
        ce_list_stats_step(&scan,store,error,sizeof error)==CE_STATS_DONE);
    assert(ce_list_stats_result(&scan)->all.reading_minutes==1);
    if(SIZE_MAX==UINT64_MAX) {
        active.words=SIZE_MAX;
        assert(ce_list_stats_start(&scan,rows,2,rows[0].name,&active,error,sizeof error));
        assert(ce_list_stats_step(&scan,NULL,error,sizeof error)==CE_STATS_MORE &&
               ce_list_stats_step(&scan,store,error,sizeof error)==CE_STATS_ERROR);
        assert(*error && !ce_list_stats_result(&scan));
    }
    assert(ce_list_stats_start(&scan,NULL,0,NULL,NULL,error,sizeof error));
    check_totals(ce_list_stats_totals(ce_list_stats_result(&scan),true),0,0,0,0,0,0);
    assert(ce_list_stats_step(&scan,NULL,error,sizeof error)==CE_STATS_DONE);
    CeStatsArticle invalid={.name="../bad.md"};
    assert(!ce_list_stats_start(&scan,&invalid,1,NULL,NULL,error,sizeof error) && ce_list_stats_result(&scan));
    ce_list_stats_cancel(&scan);
}

static size_t allocations,fail_at;
static void *fault(size_t n) {
    if(++allocations==fail_at) { errno=ENOMEM; return NULL; }
    return malloc(n);
}
static void test_fatal(NoteStore *store) {
    const CeStatsArticle rows[]={{"two.md",false},{"bad.json",true}};
    char error[256];
    CeListStatsScan scan={0};
    assert(ce_list_stats_start(&scan,rows,2,NULL,NULL,error,sizeof error));
    assert(ce_list_stats_step(&scan,NULL,error,sizeof error)==CE_STATS_ERROR && !ce_list_stats_result(&scan));
    cJSON_Hooks hooks={fault,free};
    /* Exercise an allocation failure in CeDocument creation. */
    assert(ce_list_stats_start(&scan,rows,2,NULL,NULL,error,sizeof error));
    fail_at=1; allocations=0; cJSON_InitHooks(&hooks);
    CeStatsStep r=ce_list_stats_step(&scan,store,error,sizeof error);
    cJSON_InitHooks(NULL);
    assert(r==CE_STATS_ERROR && *error && !scan.processed && !ce_list_stats_result(&scan));
    /* Derive the first JSON import allocation, after the editor has finished
     * constructing the temporary empty document. cJSON's own parse failure
     * shares a diagnostic with malformed JSON. ENOMEM must abort the scan. */
    fail_at=0; allocations=0; cJSON_InitHooks(&hooks);
    CeDocument *doc=ce_document_new(); assert(doc); ce_document_free(doc);
    fail_at=allocations+1; allocations=0; cJSON_InitHooks(NULL);
    seed(store,"two.md","{\"type\":\"doc\",\"content\":[]}");
    assert(ce_list_stats_start(&scan,rows,2,NULL,NULL,error,sizeof error));
    cJSON_InitHooks(&hooks);
    r=ce_list_stats_step(&scan,store,error,sizeof error);
    cJSON_InitHooks(NULL);
    assert(r==CE_STATS_ERROR && *error && !ce_list_stats_result(&scan));
    assert(ce_list_stats_step(&scan,store,error,sizeof error)==CE_STATS_ERROR);
    ce_list_stats_cancel(&scan);
}

int main(int argc,char **argv) {
    assert(argc==2);
    NoteStore notes={0};
    assert(note_store_init(&notes,argv[1])==NOTE_OK);
    NoteResult rm=note_store_delete(&notes,"missing.md"); assert(rm==NOTE_OK || rm==NOTE_NOT_FOUND);
    test_freeze_and_skip(&notes); test_limits(&notes); test_fatal(&notes);
    note_store_destroy(&notes);
    puts("List writing statistics, frozen selections, skipped rows, limits and cancellation passed");
    return 0;
}
