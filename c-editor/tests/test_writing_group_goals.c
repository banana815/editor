#include "writing_store.h"
#include "workspace_backup.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *catalog(NoteStore *s) {
    char *data=NULL; size_t size=0;
    assert(note_store_read(s,"catalog.json",&data,&size)==NOTE_OK);
    return data;
}
static void goal(CeWritingStore *s,const char *scope,size_t target,bool words) {
    CeWritingGroupGoal g={321,true};
    assert(ce_writing_group_goal_get(s,scope,&g) && g.target==target && g.words==words);
}
static bool edit(CeWritingStore *s,const char *scope,size_t target,bool words) {
    CeWritingGroupGoal g={target,words};
    return ce_writing_group_goal_set(s,scope,&g);
}
static void check_backup(const char *base) {
    unsigned char *zip=NULL; size_t size=0;
    char error[256],*relative=NULL,*staged=NULL;
    assert(ce_workspace_backup(base,&zip,&size,error,sizeof error));
    assert(ce_workspace_restore_stage(base,zip,size,&relative,&staged,error,sizeof error));
    CeWritingStore restored={0};
    assert(ce_writing_store_open(&restored,staged));
    goal(&restored,"",1234,false); goal(&restored,"Novel",99,true); goal(&restored,"novel",10000000,true);
    NoteStore notes={0}; char *body=NULL;
    assert(note_store_init(&notes,staged)==NOTE_OK && note_store_read(&notes,"稿.md",&body,&size)==NOTE_OK);
    assert(!strcmp(body,"unchanged manuscript"));
    free(body); note_store_destroy(&notes); ce_writing_store_close(&restored);
    free(relative); free(staged); free(zip);
}

int main(int argc,char **argv) {
    assert(argc==2);
    NoteStore notes={0},control={0};
    char path[2048]; snprintf(path,sizeof path,"%s/.notelab-writing",argv[1]);
    assert(note_store_init(&notes,argv[1])==NOTE_OK && note_store_init(&control,path)==NOTE_OK);
    assert(note_store_upsert(&notes,"稿.md","unchanged manuscript",20)==NOTE_OK);
    const char fixture[]="{\"version\":1,\"folders\":[\"Novel\",\"novel\"],\"articles\":{},"
        "\"WritingGoals\":{\"separate\":true},\"writingGoals\":{"
        "\"Novel\":{\"target\":12,\"Unit\":{\"extra\":true},\"extension\":[1,2]},"
        "\"bad\":{\"target\":15,\"unit\":\"pages\",\"private\":true},"
        "\"scalar\":7,\"unknown\":{\"data\":true}}}";
    assert(note_store_upsert(&control,"catalog.json",fixture,sizeof fixture-1)==NOTE_OK);
    CeWritingStore s={0}; assert(ce_writing_store_open(&s,argv[1]));
    goal(&s,"",0,false); goal(&s,"Novel",12,false); goal(&s,"novel",0,false);
    assert(edit(&s,"",0,true)); /* An absent target is not materialized by clearing it. */
    char *original=catalog(&control); assert(!strcmp(original,fixture)); free(original);
    assert(edit(&s,"",1234,false) && edit(&s,"Novel",99,true) && edit(&s,"novel",10000000,true));
    assert(edit(&s,"研究",12,false)); goal(&s,"研究",12,false);
    ce_writing_store_close(&s); assert(ce_writing_store_open(&s,argv[1]));
    goal(&s,"",1234,false); goal(&s,"Novel",99,true); goal(&s,"novel",10000000,true);
    CeWritingGroupGoal old={22,true};
    original=catalog(&control);
    assert(!ce_writing_group_goal_get(&s,"bad",&old) && old.target==22 && old.words);
    assert(!edit(&s,"bad",0,false) && !edit(&s,"unknown",1,false) && !edit(&s,"scalar",3,true));
    assert(!edit(&s,"../invalid",23,false) && !edit(&s,NULL,5,false) &&
           !edit(&s,"bad\xff",33,false) && !edit(&s,"",10000001,true));
    char *after=catalog(&control); assert(!strcmp(original,after)); free(after); free(original);
    CeArticleInfo info={.pinned=true};
    assert(ce_writing_article_set(&s,"稿.md",&info) && ce_writing_article_get(&s,"稿.md",&info) && info.pinned);
    check_backup(argv[1]);

    note_store_destroy(&s.catalog_store);
    assert(!edit(&s,"",99,true));
    goal(&s,"",1234,false);
    ce_writing_store_close(&s); assert(ce_writing_store_open(&s,argv[1])); goal(&s,"",1234,false);
    assert(edit(&s,"Novel",0,false) && edit(&s,"novel",0,true));
    goal(&s,"Novel",0,false); goal(&s,"novel",0,false); goal(&s,"",1234,false);
    after=catalog(&control);
    assert(strstr(after,"\"Unit\":{\"extra\":true}") && strstr(after,"\"extension\":[1,2]") &&
           strstr(after,"\"WritingGoals\":{\"separate\":true}") && strstr(after,"\"unit\":\"pages\""));
    assert(!strstr(after,"\"novel\":{"));
    free(after);
    ce_writing_store_close(&s);
    const char incompatible[]="{\"version\":1,\"folders\":[],\"articles\":{},\"writingGoals\":[\"legacy\"]}";
    assert(note_store_upsert(&control,"catalog.json",incompatible,sizeof incompatible-1)==NOTE_OK);
    assert(ce_writing_store_open(&s,argv[1]) && !ce_writing_group_goal_get(&s,"",&old) && !edit(&s,"",1,true));
    assert(ce_writing_article_set(&s,"稿.md",&info));
    after=catalog(&control); assert(strstr(after,"\"writingGoals\":[\"legacy\"]")); free(after);
    ce_writing_store_close(&s);
    const char legacy[]="{\"version\":1,\"folders\":[],\"articles\":{}}";
    assert(note_store_upsert(&control,"catalog.json",legacy,sizeof legacy-1)==NOTE_OK && ce_writing_store_open(&s,argv[1]));
    assert(edit(&s,"",20,true) && edit(&s,"",0,false));
    after=catalog(&control); assert(!strstr(after,"writingGoals")); free(after);
    ce_writing_store_close(&s); note_store_destroy(&notes); note_store_destroy(&control);
    puts("Workspace and folder writing goals, compatibility, rollback and backup passed");
    return 0;
}
