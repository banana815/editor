#include "document_publish.h"
#include "fault_alloc.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static char error[512];
static CeDocument *load(const char *json) {
    CeDocument *doc=ce_document_new(); assert(doc);
    assert(ce_document_import(doc,json,CE_FORMAT_JSON,error,sizeof error)); return doc;
}
static char *render(CeDocument *doc,CePublishFormat format) {
    char *out=ce_document_publish(doc,format,NULL,NULL,error,sizeof error);
    if(!out) fprintf(stderr,"Publish failed: %s\n",error);
    assert(out); return out;
}
static void article(void) {
    CeDocument *doc=load("{\"type\":\"doc\",\"content\":["
        "{\"type\":\"heading\",\"attrs\":{\"level\":1},\"content\":[{\"type\":\"text\",\"text\":\"文章 <script>\"}]},"
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"bold\",\"marks\":[{\"type\":\"bold\"}]},"
        "{\"type\":\"hardBreak\"},{\"type\":\"text\",\"text\":\"[literal]* & 中文\"}]},"
        "{\"type\":\"orderedList\",\"attrs\":{\"start\":3},\"content\":[{\"type\":\"listItem\",\"content\":["
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"parent\"}]},"
        "{\"type\":\"bulletList\",\"content\":[{\"type\":\"listItem\",\"content\":["
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"child\"}]}]}]}]}]}]}");
    char *before=ce_document_export_json(doc),*md=render(doc,CE_PUBLISH_MARKDOWN),*html=render(doc,CE_PUBLISH_HTML);
    assert(strstr(md,"# 文章 &lt;script&gt;\n\n**bold**  \n\\[literal\\]\\* &amp; 中文"));
    assert(strstr(md,"3. parent\n   \n   - child"));
    assert(strstr(html,"<h1>文章 &lt;script&gt;</h1>"));
    assert(strstr(html,"<ol start=\"3\"><li><p>parent</p>"));
    assert(strstr(html,"<strong>bold</strong><br>[literal]* &amp; 中文"));
    char *after=ce_document_export_json(doc); assert(!strcmp(before,after));
    assert(!ce_document_can_undo(doc) && !ce_document_is_modified(doc));
    free(before); free(after); free(md); free(html); ce_document_free(doc);
}
static void styled_and_links(void) {
    CeDocument *doc=load("{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\",\"attrs\":{\"textAlign\":\"center\"},"
        "\"content\":[{\"type\":\"text\",\"text\":\"a & b\",\"marks\":[{\"type\":\"underline\"},"
        "{\"type\":\"highlight\",\"attrs\":{\"color\":\"#ffcc00\"}},"
        "{\"type\":\"link\",\"attrs\":{\"href\":\"https://example.com/?a=1&b=2\"}}]}]}]}");
    char *out=render(doc,CE_PUBLISH_MARKDOWN);
    assert(strstr(out,"<p style=\"text-align:center\"><u><mark style=\"background-color:#ffcc00\"><a href=\"https://example.com/?a=1&amp;b=2\">a &amp; b</a></mark></u></p>"));
    free(out); ce_document_free(doc);
}
static void rejection(const char *json) {
    CeDocument *doc=load(json); char *before=ce_document_export_json(doc);
    for(int kind=CE_PUBLISH_MARKDOWN;kind<=CE_PUBLISH_XHTML;kind++) {
        assert(!ce_document_publish(doc,(CePublishFormat)kind,NULL,NULL,error,sizeof error)); assert(*error);
        char *after=ce_document_export_json(doc); assert(!strcmp(before,after)); free(after);
    }
    free(before); ce_document_free(doc);
}
static void unsupported(void) {
    rejection("{\"type\":\"doc\",\"content\":[{\"type\":\"image\",\"attrs\":{\"src\":\"https://example.com/image.png\"}}]}");
    rejection("{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"unsafe\",\"marks\":[{\"type\":\"link\",\"attrs\":{\"href\":\"javascript:alert(1)\"}}]}]}]}");
    rejection("{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"unsafe\",\"marks\":[{\"type\":\"textStyle\",\"attrs\":{\"color\":\"red; background:url(evil)\"}}]}]}]}");
    rejection("{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"unknown\",\"marks\":[{\"type\":\"unknownMark\"}]}]}]}");
    rejection("{\"type\":\"doc\",\"content\":[{\"type\":\"zoteroCitationBlock\",\"attrs\":{\"citationId\":\"x\",\"cslRenderJson\":\"POISON\"}}]}");
}
static char *fixture_markup(void *context,const struct cJSON *unused,char *err,size_t cap) {
    (void)unused; (void)err; (void)cap;
    const char *text=context;
    char *copy=malloc(strlen(text)+1);
    if(copy) strcpy(copy,text);
    return copy;
}
static void xhtml(void) {
    CeDocument *doc=load("{\"type\":\"doc\",\"content\":["
        "{\"type\":\"heading\",\"attrs\":{\"level\":3,\"textAlign\":\"right\"},\"content\":[{\"type\":\"text\",\"text\":\"潮汐 <&>\"}]},"
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"序章\",\"marks\":[{\"type\":\"bold\"},"
        "{\"type\":\"link\",\"attrs\":{\"href\":\"#section-2\"}}]},{\"type\":\"hardBreak\"}]},"
        "{\"type\":\"orderedList\",\"attrs\":{\"start\":2},\"content\":[{\"type\":\"listItem\",\"content\":["
        "{\"type\":\"heading\",\"attrs\":{\"level\":4},\"content\":[{\"type\":\"text\",\"text\":\"潮汐 <&>\"}]}]}]},"
        "{\"type\":\"horizontalRule\"},{\"type\":\"image\",\"attrs\":{\"src\":\"local\",\"alt\":\"行\\n<&\\\"\",\"caption\":\"潮\\n汐\",\"width\":250}},"
        "{\"type\":\"codeBlock\",\"attrs\":{\"language\":\"c++\"},\"content\":[{\"type\":\"text\",\"text\":\"a < b\\n&c\"}]},"
        "{\"type\":\"zoteroCitationBlock\",\"attrs\":{\"citationId\":\"c\",\"cslRenderJson\":\"POISON\"}}]}");
    const char *image="assets/tide.png",*citation="<div class=\"citation\"><em>Chen &amp; Li</em></div>";
    char *body=ce_document_publish_images(doc,CE_PUBLISH_XHTML,fixture_markup,(void *)citation,
                                         fixture_markup,(void *)image,error,sizeof error);
    assert(body);
    assert(strstr(body,"<h3 id=\"section-1\" style=\"text-align:right\">潮汐 &lt;&amp;&gt;</h3>"));
    assert(strstr(body,"<strong><a href=\"#section-2\">序章</a></strong><br/>"));
    assert(strstr(body,"<ol start=\"2\"><li><h4 id=\"section-2\">潮汐 &lt;&amp;&gt;</h4>"));
    assert(strstr(body,"<hr/>") && strstr(body,"<img src=\"assets/tide.png\" alt=\"行&#10;&lt;&amp;&quot;\""));
    assert(strstr(body,"width=\"250\"/><figcaption>潮<br/>汐</figcaption>"));
    assert(strstr(body,"<pre><code class=\"language-c++\">a &lt; b\n&amp;c</code></pre>"));
    assert(strstr(body,citation) && !strstr(body,"POISON")); free(body);
    const char *invalid[]={"<span>bad<br></span>","<span>&nbsp;</span>","<span>\x0c</span>",
        "<a href=\"#section-3\">absent</a>","<a href=\"#section-01\">absent</a>",
        "<a href=\"local-paper.html\">absent</a>","<a href=\"mailto:a@b.co\"><a href=\"#section-1\">nested</a></a>"};
    for(size_t i=0;i<sizeof invalid/sizeof *invalid;i++) {
        assert(!ce_document_publish_images(doc,CE_PUBLISH_XHTML,fixture_markup,(void *)invalid[i],
                                          fixture_markup,(void *)image,error,sizeof error));
        assert(*error);
    }
    const char *bad_encoding[]={"https://example.org/100%","https://example.org/100%2","https://example.org/a%2G",
                                "https://example.org/a b"};
    for(size_t i=0;i<sizeof bad_encoding/sizeof *bad_encoding;i++) {
        char markup[160]; snprintf(markup,sizeof markup,"<a href=\"%s\">检查链接</a>",bad_encoding[i]);
        assert(!ce_document_publish_images(doc,CE_PUBLISH_XHTML,fixture_markup,markup,fixture_markup,
                                          (void *)image,error,sizeof error));
        assert(strstr(error,"%25"));
    }
    char encoded[]="<a href=\"https://example.org/海岸%20进度100%25\">已编码</a>";
    body=ce_document_publish_images(doc,CE_PUBLISH_XHTML,fixture_markup,encoded,fixture_markup,
                                   (void *)image,error,sizeof error);
    assert(body && strstr(body,encoded)); free(body);
    ce_document_free(doc);
    doc=load("{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"x\\u000By\"}]}]}");
    assert(!ce_document_publish(doc,CE_PUBLISH_XHTML,NULL,NULL,error,sizeof error) && *error);
    ce_document_free(doc);
}
static void writing_marks(void) {
    const char *source="<p><code>a*</code><code> &amp; b</code> <s>old</s><del> text</del></p>"
        "<blockquote><p><span data-notelab-comment=\"1\"><span data-notelab-footnote=\"private note\">secret</span></span></p></blockquote>"
        "<p><span data-notelab-footnote=\"A &amp; &lt;b&gt;\">an<em>chor</em></span>"
        "<span data-notelab-comment=\"1\"><a href=\"https://private.invalid\">hidden</a></span> visible</p>"
        "<p style=\"text-align: center\"><span data-notelab-footnote=\"line&#10;[x]\">two</span></p>"
        "<p><span data-notelab-footnote=\"\">empty note</span> <span data-notelab-footnote=\"A &amp; &lt;b&gt;\">again</span></p>";
    CeDocument *doc=ce_document_new(); assert(doc && ce_document_import(doc,source,CE_FORMAT_HTML,error,sizeof error));
    char *before=ce_document_export_json(doc), *md=render(doc,CE_PUBLISH_MARKDOWN), *html=render(doc,CE_PUBLISH_HTML);
    assert(!strcmp(md,"`a* & b` ~~old text~~\n\nan*chor*[^1] visible\n\n"
        "<p style=\"text-align:center\">two[^2]</p>\n\nempty note again[^3]\n\n"
        "[^1]: A &amp; &lt;b&gt;\n[^2]: line\n    \\[x\\]\n[^3]: A &amp; &lt;b&gt;\n"));
    assert(strstr(html,"<p><code>a* &amp; b</code> <del>old text</del></p>"));
    assert(strstr(html,"an<em>chor</em><sup><a id=\"fnref-1\" href=\"#fn-1\">[1]</a></sup> visible"));
    assert(strstr(html,"two<sup><a id=\"fnref-2\" href=\"#fn-2\">[2]</a></sup>"));
    assert(strstr(html,"again<sup><a id=\"fnref-3\" href=\"#fn-3\">[3]</a></sup>"));
    assert(strstr(html,"<section class=\"notelab-footnotes\"><hr><ol>"
        "<li id=\"fn-1\">A &amp; &lt;b&gt; <a href=\"#fnref-1\">↩</a></li>"
        "<li id=\"fn-2\">line<br>[x] <a href=\"#fnref-2\">↩</a></li>"
        "<li id=\"fn-3\">A &amp; &lt;b&gt; <a href=\"#fnref-3\">↩</a></li></ol></section>"));
    assert(!strstr(html,"hidden") && !strstr(html,"secret") && !strstr(html,"private") && !strstr(html,"<blockquote>"));
    char *after=ce_document_export_json(doc); assert(before && after && !strcmp(before,after));
    char *chapter=render(doc,CE_PUBLISH_XHTML);
    assert(strstr(chapter,"<li id=\"fn-2\">line<br/>[x] <a href=\"#fnref-2\">"));
    assert(strstr(chapter,"<sup><a id=\"fnref-2\" href=\"#fn-2\">[2]</a></sup>"));
    assert(!strstr(chapter,"secret") && !strstr(chapter,"hidden"));
    free(chapter);
    assert(ce_document_prepare_publish_preview(doc,NULL,NULL,NULL,NULL,error,sizeof error));
    assert(strstr(ce_document_text(doc),"anchor[1] visible\ntwo[2]\nempty note again[3]"));
    assert(strstr(ce_document_text(doc),"[1] A & <b>\n[2] line\n[x]\n[3] A & <b>"));
    assert(!strstr(ce_document_text(doc),"secret") && !strstr(ce_document_text(doc),"hidden"));
    free(before); free(after); free(md); free(html);

    assert(ce_document_import(doc,"<p><span data-notelab-comment=\"1\">only</span></p>",CE_FORMAT_HTML,error,sizeof error));
    md=render(doc,CE_PUBLISH_MARKDOWN); html=render(doc,CE_PUBLISH_HTML);
    assert(!*md && !*html); free(md); free(html);
    assert(ce_document_import(doc,"<p></p><p><code>`x`</code> <code>  abc  </code></p>",CE_FORMAT_HTML,error,sizeof error));
    md=render(doc,CE_PUBLISH_MARKDOWN);
    assert(!strcmp(md,"\n\n`` `x` `` `   abc   `\n\n")); free(md);
    ce_document_free(doc);
}
static void malformed_footnotes(void) {
    CeDocument *doc=ce_document_new(); assert(doc);
    assert(ce_document_import(doc,"original",CE_FORMAT_TEXT,error,sizeof error));
    const char *attrs[]={"",",\"attrs\":null",",\"attrs\":[]",",\"attrs\":{}",",\"attrs\":{\"note\":null}",
        ",\"attrs\":{\"note\":3}",",\"attrs\":{\"note\":{}}",",\"attrs\":{\"note\":[]}"};
    const char *prefix="{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"x\","
        "\"marks\":[{\"type\":\"notelabFootnote\"";
    const char *suffix="}]}]}]}";
    char json[CE_FOOTNOTE_MAX_BYTES+256];
    for (size_t i=0;i<sizeof attrs/sizeof *attrs;i++) {
        snprintf(json,sizeof json,"%s%s%s",prefix,attrs[i],suffix);
        assert(!ce_document_import(doc,json,CE_FORMAT_JSON,error,sizeof error) && strstr(error,"footnote"));
    }
    char note[CE_FOOTNOTE_MAX_BYTES+2]; memset(note,'x',sizeof note-1); note[sizeof note-1]=0;
    snprintf(json,sizeof json,"%s,\"attrs\":{\"note\":\"%s\"}%s",prefix,note,suffix);
    assert(!ce_document_apply_json(doc,json) && strstr(ce_document_error(doc),"footnote"));
    assert(!strcmp(ce_document_text(doc),"original") && !ce_document_can_undo(doc));
    ce_document_free(doc);
}
static void preview_allocation_failures(void) {
    fault_install_json_hooks();
    CeDocument *doc=ce_document_new();
    const char *source="<p><span data-notelab-comment=\"1\">draft</span>"
        "<span data-notelab-footnote=\"first note\">one</span> and "
        "<span data-notelab-footnote=\"second note\">two</span></p>";
    assert(doc && ce_document_import(doc,source,CE_FORMAT_HTML,error,sizeof error));
    assert(ce_document_insert(doc,0,"saved "));
    ce_document_mark_saved(doc);
    assert(ce_document_insert(doc,0,"redo ") && ce_document_undo(doc));
    char *before=ce_document_export_json(doc); assert(before);
    CeDocument *preview=load(before);
    fault_begin(0);
    assert(ce_document_prepare_publish_preview(preview,NULL,NULL,NULL,NULL,error,sizeof error));
    size_t calls=fault_end();
    assert(calls && strstr(ce_document_text(preview),"[1] first note\n[2] second note"));
    ce_document_free(preview);
    const char *text=ce_document_text(doc);
    uint64_t revision=ce_document_revision(doc);
    size_t live=fault_live,bytes=fault_bytes;
    for(size_t point=1;point<=calls;point++) {
        fault_begin(point);
        assert(!ce_document_prepare_publish_preview(doc,NULL,NULL,NULL,NULL,error,sizeof error));
        fault_end();
        assert(*error && fault_live==live && fault_bytes==bytes);
        assert(ce_document_text(doc)==text && ce_document_revision(doc)==revision);
        assert(!ce_document_is_modified(doc) && ce_document_can_undo(doc) && ce_document_can_redo(doc));
        char *after=ce_document_export_json(doc);
        assert(after && !strcmp(before,after)); free(after);
    }
    assert(ce_document_redo(doc) && !strncmp(ce_document_text(doc),"redo saved ",11));
    free(before); ce_document_free(doc);
    assert(!fault_live && !fault_bytes);
    cJSON_InitHooks(NULL);
    printf("Footnote preview retained the document at %zu persistent JSON allocation failures\n",calls);
}
int main(void) {
    article(); styled_and_links(); unsupported(); xhtml(); writing_marks(); malformed_footnotes();
    preview_allocation_failures();
    return 0;
}
