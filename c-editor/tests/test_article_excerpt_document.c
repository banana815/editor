#include "article_excerpt_document.h"
#include "citation_cache.h"
#include "bibliography_selection.h"
#include "citations.h"
#include <cJSON.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char error[512];
static CeDocument *load(const char *json) {
    CeDocument *d=ce_document_new();
    assert(d && ce_document_import(d,json,CE_FORMAT_JSON,error,sizeof error)); return d;
}
static char *excerpt(CeDocument *d,size_t a,size_t b) {
    char *result=NULL;
    if(!ce_article_excerpt_document(d,a,b,NULL,&result,error,sizeof error)) {
        fprintf(stderr,"Excerpt failed: %s\n",error); abort();
    }
    return result;
}
static void rejected(CeDocument *d,size_t a,size_t b) {
    char sentinel[2]={0},*out=sentinel;
    assert(!ce_article_excerpt_document(d,a,b,NULL,&out,error,sizeof error) && *error && out==sentinel);
}
static const cJSON *field(const cJSON *v,const char *key) { return cJSON_GetObjectItemCaseSensitive(v,key); }
static void test_structure(void) {
    const char *source="{\"type\":\"doc\",\"attrs\":{\"citationProfile\":\"ieee\",\"citationLocale\":\"en-US\",\"private\":\"secret root\"},\"content\":["
        "{\"type\":\"heading\",\"attrs\":{\"level\":3},\"content\":[{\"type\":\"text\",\"text\":\"甲AB🙂CD\","
        "\"marks\":[{\"type\":\"bold\"},{\"type\":\"link\",\"attrs\":{\"href\":\"https://example.org\"}}]}]},"
        "{\"type\":\"orderedList\",\"attrs\":{\"start\":5},\"content\":[{\"type\":\"listItem\",\"content\":["
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"abcd\"}]}]}]},"
        "{\"type\":\"image\",\"attrs\":{\"src\":\"notelab-asset:78253200c249d4d84293b2a1e6fc803adedeba8645f38d6bc2f6734a2dfacec9.png\",\"alt\":\"picture\"}}]}";
    CeDocument *d=load(source); char *before=ce_document_export_json(d); assert(before);
    uint64_t revision=ce_document_content_revision(d);
    char *json=excerpt(d,3,9);
    CeDocument *clip=load(json); CeBlockInfo block;
    assert(!strcmp(ce_document_text(clip),"AB🙂") && ce_document_block_count(clip)==1);
    assert(ce_document_block_info(clip,0,&block) && block.kind==CE_BLOCK_HEADING && block.level==3);
    assert(strstr(json,"bold") && strstr(json,"https://example.org") && strstr(json,"ieee") && strstr(json,"en-US"));
    assert(!strstr(json,"secret root") && !strstr(json,"zoteroEndnoteSection"));
    ce_document_free(clip); free(json);
    const char *p=strstr(ce_document_text(d),"abcd"); assert(p);
    size_t a=(size_t)(p-ce_document_text(d));
    json=excerpt(d,a+1,a+3);
    clip=load(json); assert(!strcmp(ce_document_text(clip),"bc"));
    assert(strstr(json,"orderedList") && strstr(json,"listItem") && strstr(json,"\"start\":5"));
    ce_document_free(clip); free(json);
    assert(ce_document_block_info(d,2,&block));
    json=excerpt(d,block.start,block.end);
    assert(strstr(json,"notelab-asset:78253200") && strstr(json,"\"alt\":\"picture\"")); free(json);
    rejected(d,3,3); rejected(d,0,1); rejected(d,5,6); rejected(d,0,ce_document_length(d)+1);
    char *after=ce_document_export_json(d);
    assert(after && !strcmp(before,after) && revision==ce_document_content_revision(d) && !ce_document_can_undo(d));
    free(after); free(before); ce_document_free(d);

    d=load("{\"type\":\"doc\",\"content\":[{\"type\":\"unknownFrame\",\"attrs\":{\"privateBlock\":42},"
           "\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"block\"}]}]}]}");
    rejected(d,1,4);
    json=excerpt(d,0,5); assert(strstr(json,"unknownFrame") && strstr(json,"privateBlock")); free(json); ce_document_free(d);
    d=load("{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"safe\"}]},"
           "{\"type\":\"zoteroCitationBlock\",\"attrs\":{\"sourceId\":\"broken\",\"cslJson\":\"{bad\",\"cslRenderJson\":\"FAKE\"}}]}");
    json=excerpt(d,0,4); assert(strstr(json,"safe") && !strstr(json,"FAKE") && !strstr(json,"broken"));
    assert(ce_document_block_info(d,1,&block) && block.kind==CE_BLOCK_CITATION);
    rejected(d,block.start,block.end);
    free(json); ce_document_free(d);
}

static void test_citations(const char *profile,const char *expected) {
    char root[300];
    snprintf(root,sizeof root,"{\"type\":\"doc\",\"attrs\":{\"citationProfile\":\"%s\",\"citationLocale\":\"en-US\"},"
             "\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"introduction\"}]}]}",profile);
    CeDocument *d=load(root);
    CeZoteroItem item={0}; item.id=(char *)"A"; item.item_key=(char *)"A";
    item.title=(char *)"First book"; item.csl_json=(char *)"{\"id\":\"A\",\"type\":\"book\",\"title\":\"First book\","
        "\"author\":[{\"family\":\"Doe\",\"given\":\"Jane\"}],\"issued\":{\"date-parts\":[[2020]]},\"publisher\":\"Press\"}";
    char *id=NULL; assert(ce_citation_insert(d,0,&item,"","",&id,error,sizeof error)); free(id);
    char *raw=ce_document_export_json(d); cJSON *tree=cJSON_Parse(raw); free(raw); assert(tree);
    cJSON *node=NULL;
    cJSON_ArrayForEach(node,field(tree,"content")) if(!strcmp(field(node,"type")->valuestring,"zoteroCitationBlock")) {
        cJSON *attrs=cJSON_GetObjectItemCaseSensitive(node,"attrs");
        cJSON_DeleteItemFromObjectCaseSensitive(attrs,"cslRenderJson");
        assert(cJSON_AddStringToObject(attrs,"cslRenderJson","UNTRUSTED-rendered-text"));
    }
    char *tampered=cJSON_PrintUnformatted(tree); cJSON_Delete(tree);
    assert(tampered && ce_document_import(d,tampered,CE_FORMAT_JSON,error,sizeof error)); cJSON_free(tampered);
    CeBlockInfo selected={0};
    for(size_t i=0;i<ce_document_block_count(d);i++) {
        assert(ce_document_block_info(d,i,&selected)); if(selected.kind==CE_BLOCK_CITATION) break;
    }
    assert(selected.kind==CE_BLOCK_CITATION);
    char *json=excerpt(d,selected.start,selected.end);
    assert(!strstr(json,"UNTRUSTED") && !strstr(json,"introduction"));
    tree=cJSON_Parse(json); assert(tree); bool cite=false,bib=false;
    cJSON_ArrayForEach(node,field(tree,"content")) {
        const cJSON *attrs=field(node,"attrs"),*cache_json=field(attrs,"cslRenderJson");
        if(!cache_json) continue;
        assert(cJSON_IsString(cache_json)); CeCitationCache *cache=NULL;
        assert(ce_citation_cache_decode(cache_json->valuestring,strlen(cache_json->valuestring),NULL,&cache,error,sizeof error));
        if(!strcmp(field(node,"type")->valuestring,"zoteroCitationBlock")) {
            CeCslOutputString plain={0};
            assert(!cite && ce_csl_output_plain(ce_citation_cache_citation_output(cache),&plain,error,sizeof error));
            assert(!strcmp(plain.data,expected)); cite=true; ce_csl_output_string_free(&plain);
        } else {
            assert(!bib && !strcmp(field(node,"type")->valuestring,"zoteroEndnoteSection") && ce_citation_cache_entry_count(cache)==1);
            assert(strstr(field(attrs,"entriesJson")->valuestring,"First book")); bib=true;
        }
        ce_citation_cache_free(cache);
    }
    assert(cite && bib); cJSON_Delete(tree); ce_document_free(d);
    CeDocument *prepared=load(json); free(json);
    size_t last=ce_document_block_count(prepared)-1;
    assert(ce_document_block_info(prepared,last,&selected) && selected.kind==CE_BLOCK_ENDNOTES);
    rejected(prepared,selected.start,selected.end);
    char *all=excerpt(prepared,0,ce_document_length(prepared)); assert(strstr(all,"First book"));
    free(all); ce_document_free(prepared);
}

static void test_selected_bibliography_and_legacy_style(void) {
    CeDocument *d=ce_document_new(); assert(d);
    CeZoteroItem item={.id=(char *)"A",.title=(char *)"Research book",
        .csl_json=(char *)"{\"id\":\"A\",\"type\":\"book\",\"title\":\"Research book\"}"};
    const CeZoteroItem *items[]={&item};
    assert(ce_bibliography_select(d,items,1,error,sizeof error));
    CeBlockInfo section={0};
    for(size_t i=0;i<ce_document_block_count(d);i++) {
        assert(ce_document_block_info(d,i,&section)); if(section.kind==CE_BLOCK_ENDNOTES) break;
    }
    assert(section.kind==CE_BLOCK_ENDNOTES);
    char *json=excerpt(d,section.start,section.end);
    assert(strstr(json,"selectedItemsJson") && strstr(json,"Research book") && !strstr(json,"zoteroCitationBlock"));
    free(json); ce_document_free(d);

    d=load("{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"prose\"}]},"
           "{\"type\":\"zoteroEndnoteSection\",\"attrs\":{\"style\":\"ieee\",\"entriesJson\":\"{bad\"}}]}");
    assert(ce_document_insert(d,0,"New ") && ce_document_can_undo(d));
    json=excerpt(d,0,9);
    CeDocument *clip=load(json); assert(!strcmp(ce_document_text(clip),"New prose")); ce_document_free(clip);
    assert(strstr(json,"\"citationProfile\":\"ieee\"") && !strstr(json,"zoteroEndnoteSection"));
    assert(ce_document_undo(d) && !strncmp(ce_document_text(d),"prose",5) &&
           ce_document_redo(d) && !strncmp(ce_document_text(d),"New prose",9));
    free(json); ce_document_free(d);
}

int main(void) {
    test_structure(); test_selected_bibliography_and_legacy_style(); test_citations("apa","(Doe, 2020)"); test_citations("ieee","[1]");
    puts("Standalone selection manuscripts preserve structure and rebuild real APA/IEEE output");
    return 0;
}
