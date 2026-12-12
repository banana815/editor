#include "document_search.h"
#include "cJSON.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t allocation,fail_at;
static void *failing_malloc(size_t size) {
    ++allocation;
    if(fail_at && allocation>=fail_at) return NULL;
    return malloc(size);
}
static CeDocument *load(const char *text,CeFormat format) {
    CeDocument *doc=ce_document_new(); char error[256];
    assert(doc && ce_document_import(doc,text,format,error,sizeof error));
    ce_document_mark_saved(doc); return doc;
}
static void unchanged(CeDocument *doc,const char *before) {
    char *after=ce_document_export_json(doc); assert(after && !strcmp(before,after)); free(after);
}
static void search_flags(void) {
    const char *text="prefix Cat cat scatter bobcat cat2 _cat cat_ CAT\n猫cat🙂cat！\ncat\nA中 中9 _中 中_ 文中界 🙂中。";
    CeDocument *doc=load(text,CE_FORMAT_TEXT);
    unsigned both=CE_SEARCH_WHOLE_WORD|CE_SEARCH_CASE_SENSITIVE;
    size_t total,index,start,end;
    assert(ce_document_search_count(doc,"cat",0,CE_SEARCH_NONE,&total,&index) && total==11 && index==0);
    assert(ce_document_search_count(doc,"cat",0,CE_SEARCH_CASE_SENSITIVE,&total,NULL) && total==9);
    assert(ce_document_search_count(doc,"cat",0,CE_SEARCH_WHOLE_WORD,&total,NULL) && total==6);
    size_t first=(size_t)(strstr(text,"cat scatter")-text);
    size_t second=(size_t)(strstr(text,"cat🙂")-text);
    size_t last=(size_t)(strstr(text,"\ncat\n")+1-text);
    assert(ce_document_search_count(doc,"cat",second+1,both,&total,&index) && total==4 && index==2);
    assert(ce_document_search_next_ex(doc,"cat",0,false,false,both,&start,&end) && start==first && end==first+3);
    assert(ce_document_search_next_ex(doc,"cat",second,true,false,both,&start,&end) && start==first);
    assert(!ce_document_search_next_ex(doc,"cat",first,true,false,both,&start,&end));
    assert(ce_document_search_next_ex(doc,"cat",first,true,true,both,&start,&end) && start==last);
    assert(!ce_document_search_next_ex(doc,"cat",last+1,false,false,both,NULL,NULL));
    assert(ce_document_search_next_ex(doc,"cat",last+1,false,true,both,&start,&end) && start==first);
    assert(ce_document_search_count(doc,"中",SIZE_MAX,CE_SEARCH_WHOLE_WORD,&total,&index) && total==2 && index==2);
    size_t cjk=(size_t)(strstr(text,"中界")-text);
    assert(ce_document_search_next_ex(doc,"中",0,false,false,both,&start,&end) && start==cjk && end==cjk+strlen("中"));
    assert(ce_document_search_next_ex(doc,"中",cjk+1,false,false,both,&start,&end) &&
           !strncmp(text+start,"中。",strlen("中。")) && end==start+strlen("中"));
    assert(ce_document_search_count(doc,"absent",0,both,&total,&index) && !total && !index);
    total=index=42;
    assert(!ce_document_search_count(doc,"\x80",0,both,&total,&index) && total==42 && index==42);
    ce_document_free(doc);

    doc=load("aaaa",CE_FORMAT_TEXT);
    assert(ce_document_search_count(doc,"aa",1,0,&total,&index) && total==3 && index==2);
    assert(ce_document_search_next_ex(doc,"aa",2,true,false,0,&start,&end) && start==1 && end==3);
    ce_document_free(doc);
    /* A rejected whole-word occurrence still has an eligible overlapping suffix. */
    doc=load("xab-ab-ab",CE_FORMAT_TEXT); char error[256];
    assert(ce_document_search_replace_ex(doc,"ab-ab","X",0,true,both,&total,&end,error,sizeof error));
    assert(total==1 && end==5 && !strcmp(ce_document_text(doc),"xab-X"));
    ce_document_free(doc);
}
static void longform_search(void) {
    const char *fixture="{\"type\":\"doc\",\"content\":[{\"type\":\"codeBlock\",\"attrs\":{\"language\":\"c\",\"legacy\":true},\"content\":[{\"type\":\"text\",\"text\":\"find\\nfind\"}]},{\"type\":\"image\",\"attrs\":{\"alt\":\"find\"},\"content\":[]},{\"type\":\"horizontalRule\",\"content\":[]},{\"type\":\"blockquote\",\"attrs\":{\"source\":\"find\"},\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"find\"}]}]}]}";
    CeDocument *doc=load(fixture,CE_FORMAT_JSON); char *before=ce_document_export_json(doc); size_t count=0,cursor=0; char error[256];
    assert(ce_document_search_replace(doc,"find","found",0,true,&count,&cursor,error,sizeof error) && count==3);
    assert(!strncmp(ce_document_text(doc),"found\nfound\n",12)); char *json=ce_document_export_json(doc);
    assert(strstr(json,"\"alt\":\"find\"") && strstr(json,"\"source\":\"find\"") && strstr(json,"\"legacy\":true"));
    assert(ce_document_undo(doc)); unchanged(doc,before); free(json); free(before); ce_document_free(doc);
}
int main(void) {
    const char *fixture="{\"type\":\"doc\",\"attrs\":{\"unknown\":4503599627370501},\"content\":["
        "{\"type\":\"heading\",\"attrs\":{\"level\":2,\"custom\":\"keep\"},\"content\":["
        "{\"type\":\"text\",\"text\":\"hel\",\"marks\":[{\"type\":\"bold\"}],\"customText\":true},"
        "{\"type\":\"text\",\"text\":\"lo HELLO\",\"marks\":[{\"type\":\"link\",\"attrs\":{\"href\":\"https://example.org\"}}]}]},"
        "{\"type\":\"zoteroCitationBlock\",\"attrs\":{\"note\":\"hello\",\"unknown\":\"keep atom\"}},"
        "{\"type\":\"bulletList\",\"attrs\":{\"unknown\":9},\"content\":[{\"type\":\"listItem\",\"content\":["
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"中文 hello\"}]}]}]}]}";
    CeDocument *doc=load(fixture,CE_FORMAT_JSON); char error[256];
    char *before=ce_document_export_json(doc); assert(before);
    size_t count=99,cursor=99,start,end;
    assert(ce_document_search_next(doc,"HELLO",1,false,&start,&end) && start==6 && end==11);
    assert(!ce_document_search_next(doc,"keep atom",0,true,&start,&end));
    assert(!ce_document_search_next(doc,"\xEF\xBF\xBC",0,true,&start,&end));
    assert(ce_document_search_replace_ex(doc,"hello","世",0,true,CE_SEARCH_WHOLE_WORD|CE_SEARCH_CASE_SENSITIVE,
                                         &count,&cursor,error,sizeof error));
    assert(count==2 && cursor==ce_document_length(doc) && strstr(ce_document_text(doc),"世 HELLO"));
    assert(ce_document_style_at(doc,0).marks&CE_MARK_BOLD);
    assert(ce_document_style_at(doc,strlen("世 ")).marks&CE_MARK_LINK);
    assert(ce_document_undo(doc) && !ce_document_can_undo(doc) && !ce_document_is_modified(doc));
    unchanged(doc,before);
    assert(ce_document_search_replace(doc,"hello","世界",0,true,&count,&cursor,error,sizeof error));
    assert(count==3 && strstr(ce_document_text(doc),"世界 世界") && strstr(ce_document_text(doc),"中文 世界"));
    assert(cursor==ce_document_length(doc));
    assert(ce_document_style_at(doc,0).marks&CE_MARK_BOLD);
    assert(ce_document_style_at(doc,7).marks&CE_MARK_LINK);
    char *after=ce_document_export_json(doc); assert(after);
    assert(strstr(after,"4503599627370501") && strstr(after,"customText") && strstr(after,"keep atom") && strstr(after,"\"note\":\"hello\""));
    assert(ce_document_undo(doc)); unchanged(doc,before); assert(!ce_document_can_undo(doc) && !ce_document_is_modified(doc));
    assert(ce_document_redo(doc)); unchanged(doc,after); free(after);
    assert(ce_document_undo(doc));
    assert(!ce_document_search_replace(doc,"","x",0,true,&count,&cursor,error,sizeof error)); unchanged(doc,before);
    assert(!ce_document_search_replace(doc,"hello","bad\nline",0,true,&count,&cursor,error,sizeof error)); unchanged(doc,before);
    assert(!ce_document_search_replace(doc,"hello","\xED\xA0\x80",0,true,&count,&cursor,error,sizeof error)); unchanged(doc,before);
    assert(ce_document_search_replace(doc,"missing","x",0,true,&count,&cursor,error,sizeof error) && !count);
    unchanged(doc,before); assert(!ce_document_can_undo(doc));
    assert(ce_document_search_replace(doc,"中文","",0,false,&count,&cursor,error,sizeof error) && count==1);
    assert(!strstr(ce_document_text(doc),"中文")); assert(ce_document_undo(doc)); unchanged(doc,before);
    ce_document_free(doc);
    doc=load("aaaa\naaaa",CE_FORMAT_TEXT);
    assert(ce_document_search_next(doc,"aa",1,false,&start,&end) && start==1 && end==3);
    assert(ce_document_search_replace(doc,"aa","aaa",0,true,&count,&cursor,error,sizeof error));
    assert(count==4 && !strcmp(ce_document_text(doc),"aaaaaa\naaaaaa"));
    assert(ce_document_undo(doc) && !ce_document_can_undo(doc));
    assert(ce_document_search_replace(doc,"aa","X",1,false,&count,&cursor,error,sizeof error));
    assert(count==1 && cursor==2 && !strcmp(ce_document_text(doc),"aXa\naaaa"));
    assert(!ce_document_search_query_valid("a\na") && !ce_document_search_query_valid("\xC0\xAF"));
    ce_document_free(doc);
    /* Fail every cJSON allocation persistently, including final apply_json.
     * The live document must never require allocation to roll back. */
    cJSON_Hooks hooks={failing_malloc,free}; bool reached_success=false;
    for(size_t failure=1;failure<10000;failure++) {
        doc=load(fixture,CE_FORMAT_JSON); allocation=0; fail_at=failure; cJSON_InitHooks(&hooks);
        count=999; bool ok=ce_document_search_replace(doc,"hello","replacement",0,true,&count,&cursor,error,sizeof error);
        cJSON_InitHooks(NULL); fail_at=0;
        if(!ok) { unchanged(doc,before); assert(count==999 && !ce_document_can_undo(doc) && !ce_document_is_modified(doc)); }
        else { assert(count==3 && ce_document_undo(doc)); unchanged(doc,before); reached_success=true; }
        ce_document_free(doc); if(reached_success) break;
    }
    assert(reached_success); free(before);
    longform_search();
    search_flags();
    puts("document search and transactional replacement tests passed"); return 0;
}
