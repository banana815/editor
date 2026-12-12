#include "../src/document_internal.h"
#include "document_diff.h"
#include "document_publish.h"
#include "document_search.h"
#include "document_slice.h"
#include "manuscript_compile.h"
#include "publish_docx.h"
#include "publish_epub.h"
#include "bundle_archive.h"
#include "csl_xml.h"
#include "fault_alloc.h"
#include <stdio.h>

#define ATOM "\xef\xbf\xbc"
static char error[512];
static const char *gfm=
    "Left | Center | Right\n:--- | :---: | ---:\n"
    "| **bold** | *italic* | ~~strike~~ |\n"
    "| a\\|b | \x60x\\|y\x60 | [site](https://example.org/a\\|b) |";
static const char *annotated=
    "<p><span data-notelab-footnote=\"first note\">Before</span></p>"
    "<table data-id=\"manuscript\"><thead><tr><th>Term</th><th>Comment</th></tr></thead>"
    "<tbody><tr><td style=\"text-align:center\"><b>rich</b><br>"
    "<span data-notelab-footnote=\"cell note\">anchor</span></td>"
    "<td><span data-notelab-comment=\"1\">private draft</span></td></tr></tbody></table>"
    "<p><span data-notelab-footnote=\"last note\">After</span></p>";
static cJSON *field(const cJSON *n,const char *key) { return cJSON_GetObjectItemCaseSensitive(n,key); }
static cJSON *child(const cJSON *n,int i) { return cJSON_GetArrayItem(field(n,"content"),i); }
static const char *value(const cJSON *n,const char *key) {
    cJSON *v=field(n,key); assert(cJSON_IsString(v)); return v->valuestring;
}
static CeDocument *load(const char *s,CeFormat f) {
    CeDocument *d=ce_document_new(); assert(d);
    if (!ce_document_import(d,s,f,error,sizeof error)) { fprintf(stderr,"%s\n",error); abort(); }
    return d;
}
static char *published(CeDocument *d,CePublishFormat format) {
    char *s=ce_document_publish(d,format,NULL,NULL,error,sizeof error);
    if (!s) { fprintf(stderr,"%s\n",error); abort(); }
    return s;
}
static void equal(const cJSON *left,const cJSON *right) { assert(cJSON_Compare(left,right,true)); }
static void core(void) {
    _Static_assert(CE_BLOCK_IMAGE==10 && CE_BLOCK_TABLE==11,"existing block IDs must remain stable");
    CeDocument *d=load("ab",CE_FORMAT_TEXT);
    assert(ce_document_insert_table(d,1,2,2));
    assert(!strcmp(ce_document_text(d),"a\n" ATOM "\nb") && ce_document_block_count(d)==3);
    CeBlockInfo b; assert(ce_document_block_info(d,1,&b) && b.kind==CE_BLOCK_TABLE && b.start==2 && b.end==5);
    char *initial=ce_document_export_json(d); CeDocument *before=load(initial,CE_FORMAT_JSON);
    assert(ce_document_table_set_cell(d,1,1,1,"一格|B"));
    assert(!strcmp(ce_document_text(d),ce_document_text(before)));
    char *report=ce_document_diff(before,d,error,sizeof error);
    assert(report && strstr(report,"[表格] 第 2 行，第 2 列") && strstr(report,"一格|B")); free(report);
    assert(!ce_document_search_next(d,"一格",0,true,NULL,NULL));
    size_t count=0,caret=0;
    assert(ce_document_search_replace(d,"b","after",0,true,&count,&caret,error,sizeof error) && count==1);
    assert(!strcmp(ce_document_text(d),"a\n" ATOM "\nafter"));
    assert(ce_document_undo(d));
    uint64_t rev=ce_document_revision(d);
    assert(!ce_document_insert_table(d,3,1,1) && !ce_document_table_set_cell(d,1,2,0,"x"));
    assert(!ce_document_table_set_cell(d,1,0,2,"x") && !ce_document_table_set_cell(d,1,0,0,"\xff"));
    assert(!ce_document_replace_block_json(d,1,"{\"type\":\"image\"}") && ce_document_revision(d)==rev);
    CeDocumentSlice *slice=NULL,*again=NULL; bool found=false;
    assert(ce_document_slice_capture(d,b.start,b.end,&slice,NULL,error,sizeof error));
    char *html=NULL,*tsv=NULL;
    assert(ce_document_slice_plain(slice,NULL,NULL,&tsv,error,sizeof error) && !strcmp(tsv,"\t\n\t一格|B"));
    assert(ce_document_slice_html(slice,NULL,NULL,&html,error,sizeof error) && strstr(html,"<table><thead>"));
    assert(ce_document_slice_from_html(html,strlen(html),&again,&found,error,sizeof error) && found);
    CeDocument *blank=load("",CE_FORMAT_TEXT),*paste=NULL;
    assert(ce_document_slice_prepare_replace(blank,0,0,again,&paste,NULL,error,sizeof error));
    assert(!strcmp(ce_document_text(paste),ATOM));
    equal(ce_document_block_node(d,1),ce_document_block_node(paste,0));
    free(html); free(tsv); ce_document_slice_free(slice); ce_document_slice_free(again);
    ce_document_free(blank); ce_document_free(paste);
    for (size_t edge=b.start;edge<=b.end;edge+=3) {
        CeDocument *left=NULL,*right=NULL,*merged=NULL;
        assert(ce_manuscript_split(d,edge,&left,&right,error,sizeof error));
        CeManuscriptPart parts[]={{left,NULL},{right,NULL}};
        assert(ce_manuscript_merge(parts,2,false,&merged,error,sizeof error));
        equal(ce_document_root(d),ce_document_root(merged));
        ce_document_free(left); ce_document_free(right); ce_document_free(merged);
    }
    assert(ce_document_undo(d)); equal(ce_document_root(d),ce_document_root(before));
    assert(ce_document_undo(d) && !strcmp(ce_document_text(d),"ab") && !ce_document_is_modified(d));
    free(initial); ce_document_free(before); ce_document_free(d);
}
static void formats(void) {
    CeDocument *d=load(gfm,CE_FORMAT_MARKDOWN);
    const cJSON *table=ce_document_block_node(d,0);
    assert(!strcmp(ce_document_text(d),ATOM) && !strcmp(value(table,"type"),"table"));
    const char *align[]={"left","center","right"};
    const char *marks[]={"bold","italic","strike"};
    for (int c=0;c<3;++c) {
        for (int r=0;r<3;++r) assert(!strcmp(value(field(child(child(table,r),c),"attrs"),"textAlign"),align[c]));
        const cJSON *run=child(child(child(child(table,1),c),0),0);
        assert(!strcmp(value(cJSON_GetArrayItem(field(run,"marks"),0),"type"),marks[c]));
    }
    char *md=published(d,CE_PUBLISH_MARKDOWN);
    assert(strstr(md,"| :--- | :---: | ---: |") && strstr(md,"a\\|b") && strstr(md,"\x60x\\|y\x60"));
    CeDocument *again=load(md,CE_FORMAT_MARKDOWN);
    equal(ce_document_root(d),ce_document_root(again)); ce_document_free(again); free(md);
    cJSON *with_attrs=cJSON_Duplicate(table,true); assert(with_attrs);
    cJSON *a=cJSON_AddObjectToObject(with_attrs,"attrs");
    assert(cJSON_AddStringToObject(a,"data-owner","A&B"));
    assert(cJSON_AddNumberToObject(cJSON_AddObjectToObject(a,"customKey"),"version",3));
    assert(cJSON_AddStringToObject(cJSON_AddObjectToObject(child(with_attrs,1),"attrs"),"class","middle"));
    assert(cJSON_AddNumberToObject(field(child(child(with_attrs,1),2),"attrs"),"widthHint",42));
    char *json=cJSON_PrintUnformatted(with_attrs);
    assert(json && ce_document_replace_block_json(d,0,json)); cJSON_free(json);
    char *html=ce_document_export_html(d);
    assert(html && strstr(html,"data-owner=\"A&amp;B\"") && strstr(html,"<tr class=\"middle\">"));
    again=load(html,CE_FORMAT_HTML);
    equal(with_attrs,ce_document_block_node(again,0));
    free(html); ce_document_free(again); cJSON_Delete(with_attrs); ce_document_free(d);
    d=load("<table><thead data-key=\"h\"><tr><th>x</th></tr></thead>"
           "<tbody class=\"part\"><tr><td>one</td></tr></tbody><tbody><tr><td>two</td></tr></tbody></table>",CE_FORMAT_HTML);
    html=ce_document_export_html(d);
    assert(html && strstr(html,"<thead data-key=\"h\">") && strstr(html,"<tbody class=\"part\">") &&
           strstr(html,"</tbody><tbody><tr"));
    again=load(html,CE_FORMAT_HTML); equal(ce_document_root(d),ce_document_root(again));
    free(html); ce_document_free(again); ce_document_free(d);
    d=load(annotated,CE_FORMAT_HTML);
    html=published(d,CE_PUBLISH_HTML);
    assert(strstr(html,"<table><thead><tr><th>Term</th>") && strstr(html,"<tbody><tr><td style=\"text-align:center\">"));
    assert(strstr(html,"<strong>rich</strong><br>anchor<sup><a id=\"fnref-2\"") && strstr(html,"</td><td></td>"));
    assert(!strstr(html,"private draft") && !strstr(html,"notelab-comment") && strstr(html,"id=\"fn-3\">last note"));
    free(html);
    md=published(d,CE_PUBLISH_MARKDOWN);
    assert(strstr(md,"<table>") && strstr(md,"[^2]: cell note") && !strstr(md,"private draft"));
    free(md); ce_document_free(d);
    d=load("<table><tr><td><p><u>under</u></p><p>two<br>lines</p></td></tr></table>",CE_FORMAT_HTML);
    md=published(d,CE_PUBLISH_MARKDOWN); assert(strstr(md,"<table>") && strstr(md,"<u>under</u>"));
    again=load(md,CE_FORMAT_MARKDOWN);
    equal(ce_document_root(d),ce_document_root(again));
    free(md); ce_document_free(d); ce_document_free(again);
}
static void limits(void) {
    CeDocument *d=load("saved",CE_FORMAT_TEXT);
    assert(!ce_document_insert_table(d,0,201,1) && !ce_document_insert_table(d,0,1,33));
    assert(!ce_document_insert_table(d,0,0,1) && !ce_document_insert_table(d,0,1,0));
    char rows[2048]="| H |\n| --- |\n", cols[1024]="";
    for (size_t r=0;r<200;++r) strcat(rows,"| x |\n");
    for (int r=0;r<2;++r) {
        for (int c=0;c<33;++c) strcat(cols,r ? "|---" : "|h");
        strcat(cols,"|\n");
    }
    assert(!ce_document_import(d,rows,CE_FORMAT_MARKDOWN,error,sizeof error));
    assert(!ce_document_import(d,cols,CE_FORMAT_MARKDOWN,error,sizeof error));
    char html[8192]="<table>";
    for (int r=0;r<201;++r) strcat(html,"<tr><td>x</td></tr>");
    strcat(html,"</table>");
    assert(!ce_document_import(d,html,CE_FORMAT_HTML,error,sizeof error));
    assert(!ce_document_import(d,"{\"type\":\"doc\",\"content\":[{\"type\":\"table\",\"content\":[]}]}",
                               CE_FORMAT_JSON,error,sizeof error));
    CeDocument *seed=load("| H |\n| --- |",CE_FORMAT_MARKDOWN);
    for (int axis=0;axis<2;++axis) {
        cJSON *root=cJSON_Duplicate(ce_document_root(seed),true),*node=child(root,0);
        cJSON *array=field(axis ? child(node,0) : node,"content");
        int limit=axis ? CE_TABLE_MAX_COLS : CE_TABLE_MAX_ROWS;
        for (int i=0;i<limit;++i) assert(cJSON_AddItemToArray(array,cJSON_Duplicate(array->child,true)));
        char *json=cJSON_PrintUnformatted(root);
        assert(json && !ce_document_import(d,json,CE_FORMAT_JSON,error,sizeof error));
        cJSON_free(json); cJSON_Delete(root);
    }
    ce_document_free(seed);
    assert(!ce_document_is_modified(d) && !ce_document_can_undo(d) && !strcmp(ce_document_text(d),"saved"));
    assert(ce_document_insert_table(d,0,CE_TABLE_MAX_ROWS,CE_TABLE_MAX_COLS));
    assert(ce_document_table_set_cell(d,0,199,31,"last"));
    ce_document_free(d);
}
static char *xml_part(const CeBundle *zip,const char *path,const char *expanded_name) {
    for (size_t i=0;i<zip->count;++i) {
        const CeBundleEntry *e=&zip->entries[i];
        if (strcmp(e->name,path)) continue;
        CeCslXml *xml=ce_csl_xml_parse((const char *)e->data,e->size,error,sizeof error);
        assert(xml && !strcmp(xml->root->name,expanded_name));
        ce_csl_xml_free(xml);
        char *s=malloc(e->size+1); assert(s);
        memcpy(s,e->data,e->size); s[e->size]=0; return s;
    }
    assert(!"Missing archive member"); return NULL;
}
static void packages(void) {
    CeDocument *d=load(annotated,CE_FORMAT_HTML);
    unsigned char *bytes=NULL; size_t size=0; CeBundle zip={0};
    assert(ce_publish_epub(&(CePublishEpubChapter){"Essay",d},1,NULL,NULL,NULL,NULL,&bytes,&size,error,sizeof error));
    assert(ce_bundle_read(bytes,size,&zip,error,sizeof error)); free(bytes);
    char *chapter=xml_part(&zip,"OEBPS/chapter-001.xhtml","http://www.w3.org/1999/xhtml\x1f" "html");
    assert(strstr(chapter,"<table><thead><tr><th>Term</th>") && strstr(chapter,"<tbody><tr><td style=\"text-align:center\">"));
    assert(strstr(chapter,"<strong>rich</strong><br/>anchor") && strstr(chapter,"id=\"fn-2\">cell note"));
    assert(!strstr(chapter,"private draft")); free(chapter); ce_bundle_free(&zip);
    bytes=NULL; size=0;
    assert(ce_publish_docx(&(CeDocxSection){"Essay",d},1,NULL,NULL,NULL,NULL,&bytes,&size,error,sizeof error));
    assert(ce_bundle_read(bytes,size,&zip,error,sizeof error)); free(bytes);
    #define WORD "http://schemas.openxmlformats.org/wordprocessingml/2006/main\x1f"
    char *word=xml_part(&zip,"word/document.xml",WORD "document");
    assert(strstr(word,"<w:tbl><w:tblPr>") && strstr(word,"<w:tblBorders>") && strstr(word,"<w:tblGrid>"));
    assert(strstr(word,"<w:tr><w:trPr><w:tblHeader/></w:trPr><w:tc>") &&
           strstr(word,"<w:jc w:val=\"center\"/>") && strstr(word,"<w:b/>") &&
           strstr(word,"<w:footnoteReference w:id=\"2\"/>") && strstr(word,"<w:p/></w:tc>"));
    assert(!strstr(word,"private draft")); free(word);
    char *notes=xml_part(&zip,"word/footnotes.xml",WORD "footnotes");
    assert(strstr(notes,"cell note") && strstr(notes,"last note")); free(notes);
    ce_bundle_free(&zip); ce_document_free(d);
}
static void faults(void) {
    fault_install_json_hooks();
    for (int op=0;op<4;++op) {
        CeDocument *d=load("az",CE_FORMAT_TEXT);
        assert(ce_document_insert_table(d,1,1,1)); ce_document_mark_saved(d);
        char *before=ce_document_export_json(d); assert(before);
        uint64_t revision=ce_document_revision(d);
        size_t live=fault_live,bytes=fault_bytes;
        for (size_t n=1;;++n) {
            fault_begin(n);
            bool ok=op==0 ? ce_document_insert_table(d,1,2,2) :
                    op==1 ? ce_document_table_set_cell(d,1,0,0,"changed") :
                    op==2 ? ce_document_import(d,gfm,CE_FORMAT_MARKDOWN,error,sizeof error) :
                            ce_document_import(d,annotated,CE_FORMAT_HTML,error,sizeof error);
            fault_at=0;
            if (ok) { assert(!fault_rejected); break; }
            assert(fault_rejected && fault_live==live && fault_bytes==bytes);
            assert(ce_document_revision(d)==revision && !ce_document_is_modified(d) && ce_document_can_undo(d));
            char *after=ce_document_export_json(d); assert(after && !strcmp(before,after)); free(after);
        }
        free(before); ce_document_free(d); assert(!fault_live && !fault_bytes);
    }
    cJSON_InitHooks(NULL);
}
#if defined(_MSC_VER) && defined(_DEBUG)
/* Also deny each ordinary malloc/realloc in the linked document, parser and
 * history path. A failed operation must retain redo as well as the savepoint. */
static void crt_table_faults(void) {
    for (int op=0;op<3;++op) {
        size_t calls=0;
        char *expected=NULL;
        for (size_t point=0;point<=calls;++point) {
            _CrtMemState heap;
            _CrtMemCheckpoint(&heap);
            CeDocument *d=load("<p>xy</p><table><tr><th>A</th></tr><tr><td data-v=\"opaque\">"
                               "<em>old</em></td></tr></table>",CE_FORMAT_HTML);
            assert(ce_document_table_set_cell(d,1,1,0,"redo") && ce_document_undo(d));
            char *before=ce_document_export_json(d); assert(before);
            uint64_t revision=ce_document_revision(d);
            crt_fault_begin(point);
            bool ok=op==0 ? ce_document_insert_table(d,1,2,2) :
                    op==1 ? ce_document_table_apply_source(d,1,"| A |\n| ---: |\n| *new* |") :
                            ce_document_import(d,annotated,CE_FORMAT_HTML,error,sizeof error);
            size_t allocations=crt_fault_end();
            char *result=ce_document_export_json(d); assert(result);
            if (!point) {
                assert(ok && allocations && !expected);
                calls=allocations; expected=result; result=NULL;
            } else if (ok) assert(!strcmp(result,expected));
            else {
                assert(!strcmp(result,before) && revision==ce_document_revision(d));
                assert(!ce_document_is_modified(d) && ce_document_can_redo(d) && ce_document_redo(d));
            }
            free(result); free(before); ce_document_free(d);
            if (point) crt_check_released(&heap,"table transaction",point);
        }
        free(expected);
    }
}
#endif
int main(void) {
    core(); formats(); limits(); packages(); faults();
#if defined(_MSC_VER) && defined(_DEBUG)
    crt_table_faults();
#endif
    puts("Document table transactions, formats, archives and allocation failures passed");
    return 0;
}
