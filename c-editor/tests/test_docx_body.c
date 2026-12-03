#include "docx_parts.h"
#include <assert.h>
#include <stdio.h>

static void clear(DocxParts *p) {
    free(p->body.data); free(p->abstract_nums.data); free(p->nums.data); free(p->relationships.data);
}
static size_t occurrences(const char *s,const char *key) {
    size_t n=0;
    while((s=strstr(s,key))!=NULL) { ++n; s+=strlen(key); }
    return n;
}
static void must_convert(DocxParts *p,const char *xhtml) {
    if(!docx_convert_xhtml(p,xhtml)) { fprintf(stderr,"Word document body: %s\n",p->error); abort(); }
}
static void test_prose(void) {
    char error[256]={0}; DocxParts p={.error=error,.capacity=sizeof error};
    must_convert(&p,"<h1 id=\"section-1\">卷一</h1><h6 id=\"section-2\"></h6>"
        "<blockquote style=\"text-align:right\"><p><a href=\"#section-2\"><strong><em><u>文</u></em></strong></a>"
        "<a href=\"https://example.org/?a=1&amp;b=2\">访</a></p></blockquote>"
        "<p style=\"text-align:justify\"><mark>标</mark><mark style=\"background-color:#aBc\">底</mark>"
        "<span style=\"color:#7711AAff\">色</span><br/>末</p><p></p><hr/>"
        "<pre><code class=\"language-c\">a&lt;b&#13;\n中文\t x\n</code></pre>");
    const char *body=p.body.data;
    assert(strstr(body,"<w:pStyle w:val=\"Heading1\"/>") && strstr(body,"<w:pStyle w:val=\"Heading6\"/>"));
    assert(strstr(body,"<w:bookmarkStart w:id=\"2\" w:name=\"Section2\"/><w:bookmarkEnd w:id=\"2\"/>"));
    assert(strstr(body,"<w:hyperlink w:anchor=\"Section2\">") && strstr(body,"<w:b/><w:i/><w:u w:val=\"single\"/>"));
    assert(strstr(body,"<w:hyperlink r:id=\"rIdLink1\">") && p.link_count==1 && strstr(p.relationships.data,"?a=1&amp;b=2"));
    assert(strstr(body,"<w:pStyle w:val=\"Quote\"/>") && strstr(body,"<w:jc w:val=\"right\"/>") && strstr(body,"<w:jc w:val=\"both\"/>"));
    assert(strstr(body,"<w:highlight w:val=\"yellow\"/>") && strstr(body,"w:fill=\"AABBCC\"") && strstr(body,"<w:color w:val=\"7711AA\"/>"));
    assert(strstr(body,"<w:p></w:p><w:p><w:pPr><w:pBdr>") && strstr(body,"<w:pStyle w:val=\"Code\"/>"));
    assert(strstr(body,"<w:tag w:val=\"language-c\"/>") && strstr(body,"<w:tab/>") && occurrences(body,"<w:br/>")==3);
    assert(strstr(body,"中文") && strstr(body,"&lt;"));
    clear(&p);
}
static void test_lists(void) {
    char error[256]={0}; DocxParts p={.error=error,.capacity=sizeof error};
    must_convert(&p,"<ol start=\"7\"><li><p>七</p><p>续</p><ul><li><p>点</p>"
        "<ol start=\"0\"><li><p>零</p></li></ol></li></ul></li><li><p>八</p></li></ol>"
        "<ol start=\"3\"><li><ul><li></li></ul></li></ol>");
    const char *body=p.body.data;
    assert(occurrences(body,"<w:numPr>")==6 && occurrences(body,"<w:numId w:val=\"1\"/>")==2);
    assert(strstr(body,"<w:ilvl w:val=\"1\"/><w:numId w:val=\"2\"/>") && strstr(body,"<w:ilvl w:val=\"2\"/><w:numId w:val=\"3\"/>"));
    assert(strstr(body,"<w:ind w:left=\"720\"/></w:pPr><w:r><w:t xml:space=\"preserve\">续"));
    assert(occurrences(p.nums.data,"<w:num w:numId=")==5 && occurrences(p.abstract_nums.data,"<w:abstractNum w:abstractNumId=")==2);
    assert(strstr(p.nums.data,"<w:lvlOverride w:ilvl=\"2\"><w:startOverride w:val=\"0\"/>"));
    assert(strstr(p.nums.data,"<w:lvlOverride w:ilvl=\"0\"><w:startOverride w:val=\"7\"/>") &&
           strstr(p.nums.data,"<w:lvlOverride w:ilvl=\"0\"><w:startOverride w:val=\"3\"/>"));
    assert(strstr(p.abstract_nums.data,"<w:lvlText w:val=\"%3.\"/>") && strstr(p.abstract_nums.data,"<w:numFmt w:val=\"bullet\"/>"));
    clear(&p);
}
static void test_failures(void) {
    const char *bad[]={"<table/>","<div>text</div>","<p style=\"color:red\">x</p>",
        "<p><span style=\"color:#12345680\">透明色</span></p>","<pre><code>text</code><code>extra</code></pre>",
        "<ul><p>no item</p></ul>","<ol start=\"1000000000\"/>","<p><a href=\"#section-2\">bad</a></p>",
        "<h2 id=\"section-2\">no first</h2>","<figure/>","<blockquote><nl-citation id=\"X\"/></blockquote>",
        "<ul><li><ul><li><ul><li><ul><li><ul><li><ul><li><ul><li><ul><li><ul><li><ul/>"
        "</li></ul></li></ul></li></ul></li></ul></li></ul></li></ul></li></ul></li></ul></li></ul>"};
    for(size_t i=0;i<sizeof bad/sizeof *bad;i++) {
        char error[256]={0}; DocxParts p={.error=error,.capacity=sizeof error};
        assert(!docx_convert_xhtml(&p,bad[i]) && *error); clear(&p);
    }
    DocxParts empty={0}; must_convert(&empty,""); assert(!strcmp(empty.body.data,"<w:p/>")); clear(&empty);
}
int main(void) { test_prose(); test_lists(); test_failures(); return 0; }
