#include "document_publish.h"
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
int main(void) { article(); styled_and_links(); unsupported(); xhtml(); return 0; }
