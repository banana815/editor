#include "article_picker.h"
#include <assert.h>
#include <stdio.h>

static void expect(const NoteList *files,const char *query,const char *active,const char *previous,
                   const size_t *order,size_t total) {
    size_t out[20];
    assert(files->count<20);
    for(size_t cap=0;cap<=files->count+1;cap++) {
        for(size_t i=0;i<20;i++) out[i]=99;
        assert(article_picker_match(files,query,active,previous,out,cap)==total);
        size_t stored=cap<total?cap:total;
        for(size_t i=0;i<stored;i++) assert(out[i]==order[i]);
        assert(out[stored]==99);
        assert(article_picker_match(files,query,active,previous,NULL,cap)==total);
    }
}
static void manuscript_title_spans(void) {
    TitleMatchQuery query;
    const char title[]="前言\n海岸 Hidden.ASSET.TXT\n附录";
    const char *heading=strstr(title,"海岸");
    size_t length=(size_t)(strchr(heading,'\n')-heading);
    assert(title_match_prepare(&query,"海岸 hidden.asset.txt") && title_match_rank(heading,length,&query)==PICKER_EXACT);
    assert(title_match_prepare(&query,"海岸 Hi") && title_match_rank(heading,length,&query)==PICKER_PREFIX);
    assert(title_match_prepare(&query,".tXt") && title_match_rank(heading,length,&query)==PICKER_SUBSTRING);
    assert(title_match_prepare(&query,"岸 .asset TX") && title_match_rank(heading,length,&query)==PICKER_WORDS);
    assert(title_match_prepare(&query,"txt 岸") && title_match_rank(heading,length,&query)==PICKER_NO_MATCH);
    assert(title_match_prepare(&query,"附录") && title_match_rank(heading,length,&query)==PICKER_NO_MATCH);
    const char bounded[]={'X','Y','Z'}; /* No terminator belongs to the span. */
    assert(title_match_prepare(&query,"xyz") && title_match_rank(bounded,sizeof bounded,&query)==PICKER_EXACT);
    assert(title_match_rank(bounded,sizeof bounded-1,&query)==PICKER_NO_MATCH);
    char book[16384]; memset(book,'a',sizeof book); book[sizeof book-1]='b';
    assert(title_match_prepare(&query,"aaaab") && title_match_rank(book,sizeof book,&query)==PICKER_SUBSTRING);
    assert(title_match_rank(book,sizeof book-1,&query)==PICKER_NO_MATCH);
    char terms[257];
    for(size_t i=0;i<255;i++) terms[i]=i%2?' ':'a';
    terms[255]=0;
    assert(title_match_prepare(&query,terms) && query.word_count==128 && title_match_rank(book,sizeof book,&query)==PICKER_WORDS);
    terms[255]='x'; terms[256]=0;
    assert(!title_match_prepare(&query,terms) && query.word_count==128 && title_match_rank(book,sizeof book,&query)==PICKER_WORDS);
    assert(title_match_prepare(&query,NULL) && title_match_rank(book,sizeof book,&query)==PICKER_NO_MATCH);
}
int main(void) {
    manuscript_title_spans();
    char *names[]={"in River.txt","river bend.json","RIVER.md","riveRS.TXT","River.JSON","up river.md",
        "河岸.River.md","河岸手记.md",".md","  .txt","Résumé.md","Résumé.TXT","aaaab.md"};
    NoteList files={.names=names,.count=sizeof names/sizeof names[0]};
    expect(&files,NULL,names[2],names[5],(size_t[]){5,0,1,3,4,6,7,8,9,10,11,12,2},13);
    expect(&files,"",names[2],names[2],(size_t[]){0,1,3,4,5,6,7,8,9,10,11,12,2},13);
    expect(&files,"",names[0],"missing.md",(size_t[]){1,2,3,4,5,6,7,8,9,10,11,12,0},13);
    expect(&files,"","missing.md",NULL,(size_t[]){0,1,2,3,4,5,6,7,8,9,10,11,12},13);
    expect(&files,"rIvEr",names[0],names[1],(size_t[]){2,4,1,3,0,5,6},7);
    expect(&files,"河岸",NULL,NULL,(size_t[]){6,7},2);
    expect(&files,"岸",NULL,NULL,(size_t[]){6,7},2);
    expect(&files,"河岸.RivEr",NULL,NULL,(size_t[]){6},1);
    expect(&files,".md",NULL,NULL,(size_t[]){8},1);
    expect(&files,".json",NULL,NULL,NULL,0);
    expect(&files,"  .txt",NULL,NULL,(size_t[]){9},1);
    expect(&files,"résumé",NULL,NULL,(size_t[]){10},1);
    expect(&files,"É",NULL,NULL,NULL,0);
    expect(&files,"résumé",NULL,NULL,(size_t[]){11},1);
    expect(&files,"aaab",NULL,NULL,(size_t[]){12},1);
    expect(&files," River",NULL,NULL,(size_t[]){0,5},2);

    char *journals[]={"旧河岸的 Winter 手记.md","河岸 手记.md","河岸 手记 · Winter.md",
        "手记：河岸.md","河岸 · Winter field notes 手记.md","西河岸 手记.md"};
    NoteList journal={.names=journals,.count=6};
    expect(&journal,"河岸 手记",NULL,NULL,(size_t[]){1,2,5,0,4},5);
    expect(&journal,"岸 winter 手",NULL,NULL,(size_t[]){0,4},2);
    expect(&journal,"河岸 河岸",NULL,NULL,NULL,0);

    char long_name[256],long_query[258];
    memset(long_name,'a',sizeof long_name);
    memcpy(long_name+252,".md",4);
    memset(long_query,'A',sizeof long_query);
    char *single_name[]={long_name}; NoteList single={.names=single_name,.count=1};
    long_query[252]='\0'; expect(&single,long_query,long_name,NULL,(size_t[]){0},1);
    long_query[252]='A'; long_query[255]='\0'; expect(&single,long_query,NULL,NULL,NULL,0);
    long_query[255]='A'; long_query[257]='\0'; expect(&single,long_query,NULL,NULL,NULL,0);
    NoteList empty={0}; expect(&empty,"",NULL,NULL,NULL,0);
    assert(article_picker_match(NULL,"query",NULL,NULL,NULL,0)==0);
    puts("article picker ranking passed"); return 0;
}
