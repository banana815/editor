#include "publish_docx.h"
#include "bundle_archive.h"
#include "csl_xml.h"
#include "image_fixtures.h"
#include "fault_alloc.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char error[512];
static const char page_break[]="<w:p><w:r><w:br w:type=\"page\"/></w:r></w:p>";
static CeDocument *document(const char *s,CeFormat format) {
    CeDocument *doc=ce_document_new();
    assert(doc && ce_document_import(doc,s,format,error,sizeof error));
    return doc;
}
static const CeBundleEntry *entry(const CeBundle *zip,const char *name) {
    for(size_t i=0;i<zip->count;i++) if(!strcmp(zip->entries[i].name,name)) return &zip->entries[i];
    return NULL;
}
static char *xml_part(const CeBundle *zip,const char *name) {
    const CeBundleEntry *e=entry(zip,name); assert(e);
    char *s=malloc(e->size+1); assert(s);
    memcpy(s,e->data,e->size); s[e->size]=0;
    return s;
}
static size_t occurrences(const char *s,const char *needle) {
    size_t count=0;
    while((s=strstr(s,needle))!=NULL) { ++count; s+=strlen(needle); }
    return count;
}
typedef struct { size_t calls; const char *html; } Resolver;
static char *fresh_html(void *context,const struct cJSON *node,char *detail,size_t capacity) {
    Resolver *r=context;
    (void)detail; (void)capacity;
    assert(node); ++r->calls;
    if(!r->html) return NULL;
    size_t n=strlen(r->html)+1;
    char *s=malloc(n); if(s) memcpy(s,r->html,n);
    return s;
}
static CeBundle publish(const CeDocxSection *sections,size_t count,const CeDocxOptions *opt,Resolver *r,
                        CeImageStore *store,const char *fixture_dir) {
    unsigned char *out=NULL; size_t size=0;
    bool ok=ce_publish_docx(sections,count,opt,r?fresh_html:NULL,r,store,&out,&size,error,sizeof error);
    if(!ok) fprintf(stderr,"DOCX: %s\n",error);
    assert(ok && size>22 && !memcmp(out,"PK\x03\x04",4));
    if(fixture_dir) {
        NoteStore files={0};
        assert(note_store_init(&files,fixture_dir)==NOTE_OK);
        assert(note_store_export(&files,"chapters.docx",out,size)==NOTE_OK);
        note_store_destroy(&files);
    }
    CeBundle zip={0}; assert(ce_bundle_read(out,size,&zip,error,sizeof error)); free(out);
    for(size_t i=0;i<zip.count;i++) {
        const CeBundleEntry *e=&zip.entries[i];
        if(strstr(e->name,"word/media/")) continue;
        CeCslXml *xml=ce_csl_xml_parse((const char *)e->data,e->size,error,sizeof error);
        if(!xml) fprintf(stderr,"%s: %s\n",e->name,error);
        assert(xml && xml->root);
        if(!strcmp(e->name,"word/document.xml"))
            assert(!strcmp(xml->root->name,"http://schemas.openxmlformats.org/wordprocessingml/2006/main\x1f" "document"));
        ce_csl_xml_free(xml);
    }
    return zip;
}
static void reject(const CeDocxSection *sections,size_t count,const CeDocxOptions *opt,Resolver *r,CeImageStore *store) {
    unsigned char sentinel,*out=&sentinel; size_t size=123;
#if defined(_MSC_VER) && defined(_DEBUG)
    _CrtMemState before,after,delta; _CrtMemCheckpoint(&before);
#endif
    assert(!ce_publish_docx(sections,count,opt,r?fresh_html:NULL,r,store,&out,&size,error,sizeof error));
    assert(*error && out==&sentinel && size==123);
#if defined(_MSC_VER) && defined(_DEBUG)
    _CrtMemCheckpoint(&after); assert(!_CrtMemDifference(&delta,&before,&after));
#endif
}
static void json_allocation_failures(const CeDocxSection *sections,const CeDocxOptions *opt,
                                     Resolver *r,CeImageStore *store) {
    unsigned char *out=NULL;
    size_t size=0;
    fault_install_json_hooks();
    fault_begin(0);
    assert(ce_publish_docx(sections,2,opt,fresh_html,r,store,&out,&size,error,sizeof error));
    size_t calls=fault_end();
    free(out);
    assert(calls && !fault_live && !fault_bytes);
    for(size_t point=1;point<=calls;point++) {
        fault_begin(point);
        reject(sections,2,opt,r,store);
        fault_end();
        assert(!fault_live && !fault_bytes);
    }
    cJSON_InitHooks(NULL);
    printf("DOCX retained outputs at %zu persistent JSON allocation failures\n",calls);
}
/* Resolve a referenced rId against the owning relationships part rather than
 * assuming the order in which the publisher happened to allocate IDs. */
static void target(const char *doc,const char *reference,const char *rels,const char *path) {
    const char *s=strstr(doc,reference); assert(s); s+=strlen(reference);
    const char *end=strchr(s,'"'); assert(end && end-s<24);
    char id[48]; snprintf(id,sizeof id," Id=\"%.*s\"",(int)(end-s),s);
    const char *rel=strstr(rels,id); assert(rel && occurrences(rels,id)==1);
    const char *close=strchr(rel,'>'),*dest=strstr(rel,path);
    assert(close && dest && dest<close);
}
static void check_book(const CeBundle *zip) {
    assert(zip->count==11);
    char *types=xml_part(zip,"[Content_Types].xml"),*rels=xml_part(zip,"_rels/.rels");
    assert(strstr(types,"wordprocessingml.document.main+xml") && strstr(types,"/word/footnotes.xml") &&
           strstr(types,"image/png") && strstr(types,"image/jpeg") && strstr(types,"image/bmp"));
    assert(strstr(rels,"/officeDocument\" Target=\"word/document.xml\"") &&
           strstr(rels,"/metadata/core-properties\" Target=\"docProps/core.xml\""));
    free(types); free(rels);
    char *core=xml_part(zip,"docProps/core.xml");
    assert(strstr(core,"<dc:title>书 &lt;&gt;&amp;&quot;&apos;</dc:title>") &&
           strstr(core,"<dc:creator>Anne &amp; 李</dc:creator>")); free(core);
    char *s=xml_part(zip,"word/document.xml"),*styles=xml_part(zip,"word/styles.xml");
    for(unsigned i=1;i<=6;i++) {
        char needle[64]; snprintf(needle,sizeof needle,"<w:pStyle w:val=\"Heading%u\"",i); assert(strstr(s,needle));
        snprintf(needle,sizeof needle,"w:styleId=\"Heading%u\"",i); assert(strstr(styles,needle));
    }
    const char *const wanted_styles[]={"Normal","Quote","CodeBlock","InlineCode","FootnoteText"};
    for(size_t i=0;i<sizeof wanted_styles/sizeof *wanted_styles;i++) {
        char needle[64]; snprintf(needle,sizeof needle,"w:styleId=\"%s\"",wanted_styles[i]); assert(strstr(styles,needle));
    }
    free(styles);
    const char *const tokens[]={"<w:jc w:val=\"left\"","<w:jc w:val=\"center\"","<w:jc w:val=\"right\"","<w:jc w:val=\"both\"",
        "<w:b/>","<w:i/>","<w:u w:val=\"single\"","<w:strike/>","<w:rStyle w:val=\"InlineCode\"",
        "<w:highlight w:val=\"yellow\"","<w:shd w:val=\"clear\" w:fill=\"FFF19A\"","<w:color w:val=\"33AAFF\"",
        "<w:color w:val=\"7FFF7F\"",
        "<w:pStyle w:val=\"Quote\"","<w:pStyle w:val=\"CodeBlock\"","<w:tab/>","<w:br/>","<w:pBdr><w:bottom",
        "<w:ilvl w:val=\"1\"","正文 &lt;&gt;&amp;&quot;&apos;","Fresh &amp;","Smith","Second row",
        "Figure &amp; caption","descr=\"Map &lt;&amp;&quot;&apos;\"","<wp:extent cx=\"19050\" cy=\"9525\"",
        "<wp:extent cx=\"28575\" cy=\"14288\"","<a:ext cx=\"28575\" cy=\"14288\"","Chapter &lt;2&gt;"};
    for(size_t i=0;i<sizeof tokens/sizeof *tokens;i++) {
        if(!strstr(s,tokens[i])) fprintf(stderr,"Missing DOCX token: %s\n",tokens[i]);
        assert(strstr(s,tokens[i]));
    }
    assert(!strstr(s,"SECRET") && !strstr(s,"POISON") && !strstr(s,"notelab") && !strstr(s,"<table"));
    const char *split=strstr(s,page_break);
    assert(split && occurrences(s,page_break)==1 && strstr(s,"正文")<split && strstr(split,"Chapter &lt;2&gt;"));
    const char *first_ref=strstr(s,"<w:footnoteReference w:id=\"1\"");
    assert(occurrences(s,"<w:footnoteReference ")==2 && first_ref && first_ref<split &&
           strstr(split,"<w:footnoteReference w:id=\"2\""));
    assert(occurrences(s,"<wp:inline>")==4 && occurrences(s,"<w:numPr>")==4);
    char *num=xml_part(zip,"word/numbering.xml");
    assert(occurrences(num,"<w:lvl w:ilvl=")==16 && occurrences(num,"<w:lvl w:ilvl=\"7\"")==2 &&
           occurrences(num,"w:numFmt w:val=\"decimal\"")==8 && occurrences(num,"w:numFmt w:val=\"bullet\"")==8 &&
           strstr(num,"w:startOverride w:val=\"4\"") && strstr(num,"w:lvlText w:val=\"%8.\""));
    free(num);
    char *notes=xml_part(zip,"word/footnotes.xml");
    assert(occurrences(notes,"<w:footnote w:id=")==2 && strstr(notes,"<w:footnote w:id=\"1\"") &&
           strstr(notes,"<w:footnote w:id=\"2\"") && strstr(notes,"A &lt; B") && strstr(notes,"End &amp; note") &&
           occurrences(notes,"<w:footnoteRef/>")==2 && !strstr(notes,"SECRET"));
    free(notes);
    rels=xml_part(zip,"word/_rels/document.xml.rels");
    assert(strstr(rels,"/styles\" Target=\"styles.xml\"") && strstr(rels,"/numbering\" Target=\"numbering.xml\"") &&
           strstr(rels,"/footnotes\" Target=\"footnotes.xml\"") && occurrences(rels,"/image\"")==3);
    target(s,"<w:hyperlink r:id=\"",rels,"Target=\"https://example.test/?a=1&amp;b=2\" TargetMode=\"External\"");
    target(s,"<a:blip r:embed=\"",rels,"Target=\"media/image1.png\"");
    free(rels); free(s);
    const CeBundleEntry *e=entry(zip,"word/media/image1.png");
    assert(e && e->size==sizeof image_png && !memcmp(e->data,image_png,e->size));
    e=entry(zip,"word/media/image2.jpg"); assert(e && e->size==sizeof image_jpeg && !memcmp(e->data,image_jpeg,e->size));
    e=entry(zip,"word/media/image3.bmp"); assert(e && e->size==sizeof image_bmp && !memcmp(e->data,image_bmp,e->size));
}

#if defined(_MSC_VER) && defined(_DEBUG)
static void allocation_failures(const CeDocxSection *sections,const CeDocxOptions *options,Resolver *r,CeImageStore *store) {
    size_t total=0,expected_size=0; unsigned char *expected=NULL;
    assert(ce_publish_docx(sections,2,options,fresh_html,r,store,&expected,&expected_size,error,sizeof error));
    for(size_t attempt=0;attempt<=total;attempt++) {
        unsigned char sentinel,*out=&sentinel; size_t size=123;
        _CrtMemState before; _CrtMemCheckpoint(&before);
        crt_fault_begin(attempt);
        bool ok=ce_publish_docx(sections,2,options,fresh_html,r,store,&out,&size,error,sizeof error);
        size_t allocation=crt_fault_end();
        if(!attempt) { assert(ok && allocation); total=allocation; }
        if(ok) { assert(size==expected_size && !memcmp(out,expected,size)); free(out); }
        else assert(out==&sentinel && size==123 && *error);
        crt_check_released(&before,"DOCX",attempt);
    }
    free(expected); printf("Debug CRT swept %zu DOCX allocations\n",total);
}
#endif
static void invalid_documents(CeImageStore *store,const char *uri) {
    char json[4096];
    const char *const bad[]={
        "{\"type\":\"heading\",\"attrs\":{\"level\":7}}",
        "{\"type\":\"paragraph\",\"attrs\":{\"textAlign\":\"backwards\"}}",
        "{\"type\":\"unknown\"}",
        "{\"type\":\"bulletList\",\"content\":[{\"type\":\"paragraph\"}]}",
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"x\",\"marks\":[{\"type\":\"mystery\"}]}]}",
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"x\",\"marks\":[{\"type\":\"link\",\"attrs\":{\"href\":\"javascript:bad\"}}]}]}",
        "{\"type\":\"image\",\"attrs\":{\"src\":\"https://example.invalid/remote.png\"}}",
        "{\"type\":\"image\",\"attrs\":{\"width\":2.5}}",
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"\\u0001\"}]}"
    };
    for(size_t i=0;i<sizeof bad/sizeof *bad;i++) {
        snprintf(json,sizeof json,"{\"type\":\"doc\",\"content\":[%s]}",bad[i]);
        CeDocument *doc=document(json,CE_FORMAT_JSON);
        reject(&(CeDocxSection){NULL,doc},1,NULL,NULL,store); ce_document_free(doc);
    }
    char missing[83];
    assert(strlen(uri)<sizeof missing);
    memcpy(missing,uri,strlen(uri)+1); missing[14]=missing[14]=='f'?'0':'f';
    snprintf(json,sizeof json,"{\"type\":\"doc\",\"content\":[{\"type\":\"image\",\"attrs\":{\"src\":\"%s\"}}]}",missing);
    CeDocument *doc=document(json,CE_FORMAT_JSON);
    reject(&(CeDocxSection){NULL,doc},1,NULL,NULL,store); ce_document_free(doc);
    /* The ninth level cannot be expressed by either eight-level definition. */
    const char open[]="<ul><li><p>level</p>",close[]="</li></ul>";
    char *at=json;
    for(unsigned i=0;i<9;i++) { memcpy(at,open,sizeof open-1); at+=sizeof open-1; }
    for(unsigned i=0;i<9;i++) { memcpy(at,close,sizeof close-1); at+=sizeof close-1; }
    *at=0;
    doc=document(json,CE_FORMAT_HTML); reject(&(CeDocxSection){NULL,doc},1,NULL,NULL,store); ce_document_free(doc);
}
static void archive_limit(void) {
    size_t n=512*1024;
    char *text=malloc(n+1); assert(text); memset(text,'a',n); text[n]=0;
    CeDocument *doc=document(text,CE_FORMAT_TEXT); free(text);
    CeDocxSection repeated[256];
    for(size_t i=0;i<256;i++) repeated[i]=(CeDocxSection){NULL,doc};
    /* The text alone occupies 128 MiB. The body markup and other parts must
     * be charged to the same budget before a ZIP buffer is handed out. */
    reject(repeated,256,NULL,NULL,NULL); assert(strstr(error,"128 MiB"));
    ce_document_free(doc);
}
static void exercise(const char *root) {
    CeImageStore store={0}; assert(ce_image_store_open(&store,root));
    char png[83],jpg[83],bmp[83],json[3072];
    assert(ce_image_store_add(&store,image_png,sizeof image_png,png,NULL));
    assert(ce_image_store_add(&store,image_jpeg,sizeof image_jpeg,jpg,NULL));
    assert(ce_image_store_add(&store,image_bmp,sizeof image_bmp,bmp,NULL));
    CeDocument *article=document(
        "<h1 style=\"text-align:center\">一</h1><h2 style=\"text-align:right\">二</h2><h3>三</h3>"
        "<h4>四</h4><h5>五</h5><h6>六</h6><p style=\"text-align:justify\">正文 &lt;&gt;&amp;&quot;&apos; "
        "<strong><em><del><u><code>styled</code></u></del></em></strong>"
        "<mark>default</mark><mark data-color=\"#fff19a\">shade</mark><span style=\"color:#3af\">blue</span>"
        "<span style=\"color:rgba(0,100%,0,0.5)\">green tint</span>"
        "<a href=\"https://example.test/?a=1&amp;b=2\">link</a></p>"
        "<blockquote><p style=\"text-align:left\">Quote</p></blockquote><pre><code>line 1\n\tline 2</code></pre><hr>"
        "<ol start=\"4\"><li><p>Item</p><p>Continuation</p><ul><li><p>Nested</p></li></ul></li>"
        "<li><p>Next</p></li></ol><ol><li><p>Restart</p></li></ol>"
        "<p><span data-notelab-footnote=\"A &lt; B\">an<em>chor</em></span>"
        "<span data-notelab-comment=\"1\"><span data-notelab-footnote=\"SECRET note\">SECRET text</span></span></p>",
        CE_FORMAT_HTML);
    snprintf(json,sizeof json,"{\"type\":\"doc\",\"content\":["
        "{\"type\":\"image\",\"attrs\":{\"src\":\"%s\",\"alt\":\"Map <&\\\"'\",\"caption\":\"Figure & caption\"}},"
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"Before\"},"
        "{\"type\":\"image\",\"attrs\":{\"src\":\"%s\",\"width\":3}},{\"type\":\"text\",\"text\":\"after\"}]},"
        "{\"type\":\"image\",\"attrs\":{\"src\":\"%s\"}},{\"type\":\"image\",\"attrs\":{\"src\":\"%s\"}},"
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"end\",\"marks\":["
        "{\"type\":\"notelabFootnote\",\"attrs\":{\"note\":\"End & note\"}}]}]},"
        "{\"type\":\"zoteroCitationBlock\",\"attrs\":{\"citationId\":\"c\",\"cslRenderJson\":\"POISON\"}},"
        "{\"type\":\"zoteroEndnoteSection\",\"attrs\":{\"entriesJson\":\"POISON\"}}]}",png,png,jpg,bmp);
    CeDocument *gallery=document(json,CE_FORMAT_JSON);
    CeDocxSection sections[]={{"Chapter 1",article},{"Chapter <2>",gallery}};
    CeDocxOptions opt={"书 <>&\"'","Anne & 李"};
    Resolver r={0,"<div title='a > b'>Fresh &amp; <em>Smith</em></div>"
                  "<table><colgroup><col></colgroup><tr><td>[2]</td><td>Second&nbsp;row</td></tr></table>"};
    char *before=ce_document_export_json(article),*other=ce_document_export_json(gallery);
    CeBundle zip=publish(sections,2,&opt,&r,&store,root);
    assert(r.calls==2); check_book(&zip); ce_bundle_free(&zip);
    json_allocation_failures(sections,&opt,&r,&store);
#if defined(_MSC_VER) && defined(_DEBUG)
    allocation_failures(sections,&opt,&r,&store);
#endif
    reject(NULL,1,NULL,NULL,NULL); reject(sections,0,NULL,NULL,NULL);
    reject(sections,CE_BUNDLE_MAX_ENTRIES+1,NULL,NULL,NULL);
    reject(&(CeDocxSection){0},1,NULL,NULL,NULL);
    reject(sections,1,&(CeDocxOptions){"\xc0\xaf",NULL},NULL,NULL);
    reject(sections,1,&(CeDocxOptions){NULL,"\xef\xbf\xbe"},NULL,NULL);
    reject(sections+1,1,NULL,NULL,&store); reject(sections+1,1,NULL,&r,NULL);
    r.html=NULL; reject(sections+1,1,NULL,&r,&store);
    r.html="<b>broken</i>"; reject(sections+1,1,NULL,&r,&store);
    r.html="<b>\xff</b>"; reject(sections+1,1,NULL,&r,&store);
    invalid_documents(&store,png);
    char *after=ce_document_export_json(article),*after_other=ce_document_export_json(gallery);
    assert(before && after && other && after_other && !strcmp(before,after) && !strcmp(other,after_other));
    assert(!ce_document_is_modified(article) && !ce_document_can_undo(gallery));
    free(before); free(after); free(other); free(after_other);
    ce_document_free(article); ce_document_free(gallery);
    CeDocument *plain=document("<p><span data-notelab-comment=\"1\">SECRET</span></p>"
        "<ul><li><ul><li><p><span data-notelab-comment=\"1\">SECRET</span></p></li></ul></li></ul><p>Visible</p>",CE_FORMAT_HTML);
    zip=publish(&(CeDocxSection){"Single",plain},1,NULL,NULL,NULL,NULL);
    assert(zip.count==7 && !entry(&zip,"word/footnotes.xml"));
    char *body=xml_part(&zip,"word/document.xml"),*rels=xml_part(&zip,"word/_rels/document.xml.rels");
    char *core=xml_part(&zip,"docProps/core.xml"),*types=xml_part(&zip,"[Content_Types].xml");
    assert(occurrences(body,"<w:p>")==1 && !strstr(body,page_break) && !strstr(body,"SECRET") &&
           strstr(body,"Visible") && !strstr(rels,"footnotes") && !strstr(types,"footnotes") && strstr(core,"<dc:title>Single</dc:title>"));
    free(body); free(rels); free(core); free(types); ce_bundle_free(&zip);
    ce_document_free(plain); ce_image_store_close(&store);
}
int main(int argc,char **argv) {
#if defined(_MSC_VER) && defined(_DEBUG)
    _set_error_mode(_OUT_TO_STDERR); _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE); _CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
#endif
    assert(argc==2); exercise(argv[1]); archive_limit();
    puts("DOCX package, rich text, lists, notes, images, sections, citations and atomic failure checks passed");
    return 0;
}
