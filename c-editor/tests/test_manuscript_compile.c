#include "manuscript_compile.h"
#include "fault_alloc.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static char error[512];
static CeDocument *load(const char *source) {
    CeDocument *doc=ce_document_new();
    assert(doc && ce_document_import(doc,source,CE_FORMAT_AUTO,error,sizeof error));
    return doc;
}
static void same(const CeDocument *doc,const char *expected) {
    char *json=ce_document_export_json(doc);
    assert(json && !strcmp(json,expected)); free(json);
}
static const char rich[]=
    "{\"type\":\"doc\",\"attrs\":{\"edition\":2},\"extension\":true,\"content\":["
    "{\"type\":\"heading\",\"attrs\":{\"level\":2,\"custom\":7},\"content\":["
    "{\"type\":\"text\",\"text\":\"甲ab\",\"legacy\":42,\"marks\":[{\"type\":\"bold\"},"
    "{\"type\":\"notelabFootnote\",\"attrs\":{\"note\":\"source\",\"future\":1}}]}]},"
    "{\"type\":\"image\",\"attrs\":{\"alt\":\"original\",\"future\":9}},"
    "{\"type\":\"futureBlock\",\"attrs\":{\"x\":3}}]}";
static void test_split(void) {
    CeDocument *doc=load(rich),*a=NULL,*b=NULL;
    char *original=ce_document_export_json(doc);
    assert(ce_manuscript_split(doc,4,&a,&b,error,sizeof error));
    assert(!strcmp(ce_document_text(a),"甲a") && !strncmp(ce_document_text(b),"b\n",2));
    CeDocument *halves[]={a,b};
    for(size_t i=0;i<2;i++) {
        CeStyle style=ce_document_style_at(halves[i],0);
        assert((style.marks&(CE_MARK_BOLD|CE_MARK_FOOTNOTE))==(CE_MARK_BOLD|CE_MARK_FOOTNOTE));
        assert(!strcmp(style.footnote,"source"));
        char *json=ce_document_export_json(halves[i]);
        assert(json && strstr(json,"\"edition\":2") && strstr(json,"\"extension\":true") &&
               strstr(json,"\"custom\":7") && strstr(json,"\"legacy\":42") && strstr(json,"\"future\":1"));
        free(json); ce_document_free(halves[i]);
    }
    for(size_t offset=5;offset<=6;offset++) {
        assert(ce_manuscript_split(doc,offset,&a,&b,error,sizeof error));
        assert(ce_document_block_count(a)==1 && ce_document_block_count(b)==2);
        char *json=ce_document_export_json(b); assert(json && strstr(json,"original") && strstr(json,"futureBlock"));
        free(json); ce_document_free(a); ce_document_free(b);
    }
    const size_t bad[]={1,7,8,SIZE_MAX};
    for(size_t i=0;i<sizeof bad/sizeof bad[0];i++)
        assert(!ce_manuscript_split(doc,bad[i],&a,&b,error,sizeof error) && !a && !b && *error);
    assert(ce_manuscript_split(doc,0,&a,&b,error,sizeof error) && !ce_document_length(a)); same(b,original);
    ce_document_free(a); ce_document_free(b);
    assert(ce_manuscript_split(doc,ce_document_length(doc),&a,&b,error,sizeof error) && !ce_document_length(b));
    same(a,original); ce_document_free(a); ce_document_free(b);
    same(doc,original); assert(!ce_document_can_undo(doc)); ce_document_free(doc); free(original);

    doc=load("{\"type\":\"doc\",\"content\":[{\"type\":\"orderedList\",\"attrs\":{\"start\":7,\"x\":4},\"content\":["
        "{\"type\":\"listItem\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"A\"}]}]},"
        "{\"type\":\"listItem\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"BC\"}]}]}]},"
        "{\"type\":\"invisible\",\"content\":[]}]}");
    assert(ce_manuscript_split(doc,2,&a,&b,error,sizeof error));
    assert(!strcmp(ce_document_text(a),"A") && !strcmp(ce_document_text(b),"BC"));
    char *right=ce_document_export_json(b);
    assert(right && strstr(right,"\"start\":8") && strstr(right,"invisible") && strstr(right,"\"x\":4"));
    free(right); ce_document_free(a); ce_document_free(b); ce_document_free(doc);
}
static void test_merge(void) {
    CeDocument *a=load(rich),*b=load("{\"type\":\"doc\",\"attrs\":{\"author\":\"Ada\"},\"content\":["
        "{\"type\":\"zoteroCitationBlock\",\"attrs\":{\"citationId\":\"c1\",\"itemKey\":\"source\",\"custom\":34}}]}");
    CeDocument *c=load("tail"),*out=NULL; CeManuscriptPart parts[]={{a,NULL},{b,NULL},{c,"Label"}};
    for(int divider=0;divider<=1;divider++) {
        assert(ce_manuscript_merge(parts,3,divider!=0,&out,error,sizeof error));
        assert(ce_document_block_count(out)==5+(size_t)divider*2);
        char *json=ce_document_export_json(out);
        assert(json && strstr(json,"source") && strstr(json,"notelabFootnote") && strstr(json,"bold") && strstr(json,"image") &&
               strstr(json,"futureBlock") && strstr(json,"\"custom\":34") && strstr(json,"edition") && strstr(json,"Ada"));
        assert((strstr(json,"horizontalRule")!=NULL)==(divider!=0) && !strstr(json,"Label"));
        free(json); ce_document_free(out);
    }
    parts[0].doc=b; assert(!ce_manuscript_merge(parts,3,false,&out,error,sizeof error) && !out && strstr(error,"citationId"));
    CeDocument *conflict=load("{\"type\":\"doc\",\"attrs\":{\"edition\":3}}");
    parts[0].doc=a; parts[1].doc=conflict;
    assert(!ce_manuscript_merge(parts,2,false,&out,error,sizeof error) && !out && strstr(error,"edition"));
    parts[1].doc=NULL; assert(!ce_manuscript_merge(parts,2,false,&out,error,sizeof error) && !out);
    ce_document_free(conflict); ce_document_free(a); ce_document_free(b); ce_document_free(c);
}
static void test_failures(void) {
    CeDocument *doc=load(rich),*text=load("{\"type\":\"doc\",\"attrs\":{\"author\":\"Ada\"}}"),*a=NULL,*b=NULL;
    CeManuscriptPart parts[]={{doc,NULL},{text,NULL}};
    char *original=ce_document_export_json(doc),*other=ce_document_export_json(text);
    assert(original && other);
    fault_install_json_hooks();
    for(int merge=0;merge<=1;merge++) {
        size_t calls=0;
        for(size_t point=0;point<=calls;point++) {
            fault_begin(point);
            bool ok=merge?ce_manuscript_merge(parts,2,true,&a,error,sizeof error):
                          ce_manuscript_split(doc,4,&a,&b,error,sizeof error);
            size_t attempted=fault_end();
            if(!point) {
                assert(ok && attempted && a && (merge || b));
                calls=attempted; ce_document_free(a); ce_document_free(b); a=b=NULL;
            } else assert(!ok && !a && !b && *error);
            assert(!fault_live && !fault_bytes);
            same(doc,original); same(text,other);
            assert(!ce_document_can_undo(doc) && !ce_document_can_undo(text));
        }
        printf("Manuscript %s retained inputs at %zu allocation failures\n",merge?"merge":"split",calls);
    }
    cJSON_InitHooks(NULL);
    free(original); free(other); ce_document_free(doc); ce_document_free(text);
}
static void test_bounds(void) {
    size_t n=8u*1024u*1024u;
    char *large=malloc(n+1); assert(large); memset(large,'x',n); large[n]=0;
    CeDocument *doc=load(large),*out=NULL; free(large);
    CeManuscriptPart parts[]={{doc,NULL},{doc,NULL}};
    assert(!ce_manuscript_merge(parts,2,false,&out,error,sizeof error) && !out && *error);
    ce_document_free(doc);
    /* Many cheap scalar values in one unknown attribute isolate the node
     * budget from both the byte limit and the editor's visible block index. */
    const char prefix[]="{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\",\"attrs\":{\"payload\":[";
    n=125000; large=malloc(sizeof prefix+2*n+16); assert(large); memcpy(large,prefix,sizeof prefix-1);
    char *p=large+sizeof prefix-1;
    for(size_t i=0;i<n;i++) { *p++='0'; *p++=','; }
    memcpy(p-1,"]}}]}",sizeof "]}}]}"); doc=load(large); free(large);
    parts[0].doc=parts[1].doc=doc;
    assert(!ce_manuscript_merge(parts,2,false,&out,error,sizeof error) && !out && strstr(error,"250,000"));
    ce_document_free(doc);
}
static void group_allocation_failures(NoteStore *notes,CeWritingStore *store,const CeDocument *live_doc) {
    fault_install_json_hooks();
    CeCompiledManuscript group={0},probe={0};
    assert(ce_manuscript_compile_group(notes,store,"Book",false,false,NULL,NULL,&group,error,sizeof error));
    CeCompiledManuscript previous=group;
    char *compiled=ce_document_export_json(group.doc),*draft=ce_document_export_json(live_doc);
    uint64_t revision=ce_document_revision(live_doc);
    assert(compiled && draft);
    fault_begin(0);
    assert(ce_manuscript_compile_group(notes,store,"Book",true,true,"z.json",live_doc,&probe,error,sizeof error));
    size_t calls=fault_end();
    assert(calls && probe.included_sheets==4 && probe.skipped_material_sheets==1);
#if defined(_MSC_VER) && defined(_DEBUG)
    char *expected=ce_document_export_json(probe.doc); assert(expected);
    CeWritingStats expected_stats=probe.stats;
#endif
    ce_manuscript_compiled_free(&probe);
    size_t live=fault_live,bytes=fault_bytes;
    for(size_t point=1;point<=calls;point++) {
        fault_begin(point);
        assert(!ce_manuscript_compile_group(notes,store,"Book",true,true,"z.json",live_doc,&group,error,sizeof error));
        fault_end();
        assert(*error && fault_live==live && fault_bytes==bytes);
        assert(group.doc==previous.doc && group.included_sheets==previous.included_sheets &&
               group.skipped_material_sheets==previous.skipped_material_sheets &&
               group.stats.characters==previous.stats.characters && group.stats.words==previous.stats.words &&
               group.stats.paragraphs==previous.stats.paragraphs && group.stats.reading_minutes==previous.stats.reading_minutes);
        same(group.doc,compiled); same(live_doc,draft);
        assert(ce_document_revision(live_doc)==revision);
    }
    free(compiled); free(draft); ce_manuscript_compiled_free(&group);
    assert(!fault_live && !fault_bytes);
    cJSON_InitHooks(NULL);
    printf("Group compilation retained the previous manuscript at %zu allocation failures\n",calls);
#if defined(_MSC_VER) && defined(_DEBUG)
    /* Include filename enumeration, row sorting and document indexes, all of
     * which allocate outside cJSON. Compare even a recovered success in full. */
    size_t total=0;
    for(size_t point=0;point<=total;point++) {
        _CrtMemState before; _CrtMemCheckpoint(&before);
        crt_fault_begin(point);
        bool ok=ce_manuscript_compile_group(notes,store,"Book",true,true,"z.json",live_doc,&probe,error,sizeof error);
        size_t attempted=crt_fault_end();
        if(!point) { assert(ok && attempted); total=attempted; }
        if(ok) {
            same(probe.doc,expected);
            assert(probe.included_sheets==4 && probe.skipped_material_sheets==1 &&
                   probe.stats.words==expected_stats.words && probe.stats.characters==expected_stats.characters &&
                   probe.stats.paragraphs==expected_stats.paragraphs && probe.stats.reading_minutes==expected_stats.reading_minutes);
            ce_manuscript_compiled_free(&probe);
        } else assert(*error && !probe.doc && !probe.included_sheets && !probe.skipped_material_sheets);
        crt_check_released(&before,"Group compilation",point);
    }
    free(expected);
    printf("Debug CRT swept %zu group compilation allocations\n",total);
#endif
}
static void test_group(const char *root) {
    NoteStore notes={0}; CeWritingStore store={0};
    assert(note_store_init(&notes,root)==NOTE_OK && ce_writing_store_open(&store,root));
    const struct { const char *name,*folder,*text; int order; bool pinned,material; } rows[]={
        {"z.json","Book","one disk",9,true,false},{"c.md","Book/Child","three words",-4,false,false},
        {"a.txt","Book","two",2,false,false},{"b.txt","Book","four",2,false,false},
        {"material.json","Book/Child","{unreadable",1,false,true},{"outside.json","Bookish","{unreadable",0,false,false}};
    for(size_t i=0;i<sizeof rows/sizeof rows[0];i++) {
        assert(note_store_write_atomic(&notes,rows[i].name,rows[i].text,strlen(rows[i].text))==NOTE_OK);
        CeArticleInfo info={.order=rows[i].order,.pinned=rows[i].pinned,.material=rows[i].material};
        int length=snprintf(info.folder,sizeof info.folder,"%s",rows[i].folder);
        assert(length>0 && (size_t)length<sizeof info.folder && ce_writing_article_set(&store,rows[i].name,&info));
    }
    CeCompiledManuscript group={0}; CeDocument *live=load("live draft here");
    group_allocation_failures(&notes,&store,live);
    assert(ce_manuscript_compile_group(&notes,&store,"Book",true,false,"z.json",live,&group,error,sizeof error));
    assert(group.included_sheets==4 && group.skipped_material_sheets==1 &&
           !strcmp(ce_document_text(group.doc),"live draft here\nthree words\ntwo\nfour"));
    assert(group.stats.words==7 && group.stats.paragraphs==4 && group.stats.characters==30 && group.stats.reading_minutes==1);
    assert(ce_manuscript_compile_group(&notes,&store,"Book",false,true,NULL,NULL,&group,error,sizeof error));
    assert(group.included_sheets==3 && !group.skipped_material_sheets && group.stats.words==4 && ce_document_block_count(group.doc)==5);
    assert(note_store_save(&notes,"a.txt","bad\0bytes",9)==NOTE_OK); CeDocument *old=group.doc;
    assert(!ce_manuscript_compile_group(&notes,&store,"Book",true,false,NULL,NULL,&group,error,sizeof error));
    assert(group.doc==old && strstr(error,"a.txt") && !strcmp(ce_document_text(live),"live draft here"));
    size_t too_large=16u*1024u*1024u+1;
    char *oversized=calloc(too_large,1); assert(oversized);
    assert(note_store_save(&notes,"a.txt",oversized,too_large)==NOTE_OK); free(oversized);
    assert(!ce_manuscript_compile_group(&notes,&store,"Book",true,false,NULL,NULL,&group,error,sizeof error));
    assert(group.doc==old && strstr(error,"a.txt"));
    assert(ce_manuscript_compile_group(&notes,&store,"Book",true,false,"a.txt",live,&group,error,sizeof error));
    assert(strstr(ce_document_text(group.doc),"live draft here") && group.stats.words==8);
    assert(note_store_save(&notes,"a.txt","two",3)==NOTE_OK);
    assert(ce_manuscript_compile_group(&notes,&store,"Empty",true,false,NULL,NULL,&group,error,sizeof error));
    assert(group.doc && !group.included_sheets && !group.stats.words);
    ce_manuscript_compiled_free(&group); ce_manuscript_compiled_free(&group);
    ce_document_free(live); ce_writing_store_close(&store); note_store_destroy(&notes);
}
int main(int argc,char **argv) {
    assert(argc==2);
    char root[2048]; struct timespec stamp;
    assert(timespec_get(&stamp,TIME_UTC)==TIME_UTC);
    int n=snprintf(root,sizeof root,"%s/run-%lld-%09ld",argv[1],(long long)stamp.tv_sec,stamp.tv_nsec);
    assert(n>0 && (size_t)n<sizeof root);
    test_split(); test_merge(); test_failures(); test_bounds(); test_group(root);
    puts("Manuscript split, merge, group compilation, JSON limits and allocation failures passed");
    return 0;
}
