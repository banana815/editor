#include "document_publish.h"
#include "epub_export.h"
#include "image_fixtures.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *read_text(const CeBundle *bundle,const char *name) {
    for(size_t i=0;i<bundle->count;i++) {
        const CeBundleEntry *entry=&bundle->entries[i];
        if(strcmp(entry->name,name)) continue;
        char *text=malloc(entry->size+1);
        assert(text);
        memcpy(text,entry->data,entry->size);
        text[entry->size]=0;
        return text;
    }
    assert(!"Missing EPUB resource");
    return NULL;
}

static void invalid_export(const CeDocument *doc,const char *title,const char *body,const char *date,
                           const CeBundleEntry *assets,size_t count) {
    char error[256]={0};
    unsigned char sentinel=42,*output=&sentinel;
    size_t size=9;
    assert(!ce_epub_export(doc,title,body,date,assets,count,&output,&size,error,sizeof error));
    assert(*error && output==&sentinel && size==9);
}

#define COVER "assets/78253200c249d4d84293b2a1e6fc803adedeba8645f38d6bc2f6734a2dfacec9.png"
#define FIGURE "<figure><img src=\"" COVER "\" alt=\"Cover\"/></figure>"

static CeBundle collection(const char *title,const CeEpubChapter *chapters,size_t count,const char *date,
                           const CeBundleEntry *assets,size_t files,char id[65]) {
    char error[256];
    unsigned char *zip=NULL;
    size_t size=0;
    CeBundle bundle={0};
    assert(ce_epub_export_book(title,chapters,count,date,assets,files,&zip,&size,error,sizeof error));
    assert(ce_bundle_read(zip,size,&bundle,error,sizeof error));
    free(zip);
    char *opf=read_text(&bundle,"package.opf");
    const char *hash=strstr(opf,">notelab-sha256-");
    assert(hash);
    hash+=strlen(">notelab-sha256-");
    assert(!strncmp(hash+64,"</dc:identifier>",16));
    memcpy(id,hash,64); id[64]=0;
    free(opf);
    return bundle;
}

static void invalid_collection(const CeEpubChapter *chapters,size_t count,const CeBundleEntry *assets,size_t files) {
    char error[256]={0};
    unsigned char sentinel=42,*output=&sentinel;
    size_t size=9;
    assert(!ce_epub_export_book("Book",chapters,count,"2024-02-29T23:59:59Z",
                                assets,files,&output,&size,error,sizeof error));
    assert(*error && output==&sentinel && size==9);
}

static void test_collection(void) {
    const char *date="2024-02-29T23:59:59Z",*title="作品 & essays";
    CeEpubChapter chapters[]={
        {"甲 <1>","<h2 id=\"section-1\"><em>风</em> &amp; <b>rain</b><br/>雪</h2>"
                  "<h6 id=\"section-2\">　</h6><h3 id=\"section-3\">港</h3>" FIGURE},
        {"甲 <1>","<h1 id=\"section-1\">后记</h1><p>second chapter</p>" FIGURE},
        {"无标题节","<p>没有小标题。</p>"}
    };
    unsigned char copy[sizeof image_png];
    memcpy(copy,image_png,sizeof copy);
    CeBundleEntry assets[]={{COVER,image_png,sizeof image_png},{COVER,copy,sizeof copy}};
    char original[65],other[65];
    CeBundle book=collection(title,chapters,3,date,assets,2,original);
    assert(book.count==8);
    assert(!strcmp(book.entries[0].name,"mimetype") && book.entries[0].size==20);
    char *opf=read_text(&book,"package.opf"),*nav=read_text(&book,"nav.xhtml");
    assert(strstr(opf,"<dc:title>作品 &amp; essays</dc:title>") &&
           strstr(opf,"<spine><itemref idref=\"chapter-1\"/><itemref idref=\"chapter-2\"/><itemref idref=\"chapter-3\"/></spine>"));
    const char *image=strstr(opf,"href=\"" COVER "\" media-type=\"image/png\"");
    assert(image && !strstr(image+strlen("href=\"" COVER "\""),COVER));
    assert(strstr(nav,"<li><a href=\"chapter-1.xhtml\">甲 &lt;1&gt;</a><ol>"
                      "<li><a href=\"chapter-1.xhtml#section-1\">风 &amp; rain\n雪</a><ol>"
                      "<li><a href=\"chapter-1.xhtml#section-2\">第 2 节</a></li>"
                      "<li><a href=\"chapter-1.xhtml#section-3\">港</a></li></ol></li></ol></li>"
                      "<li><a href=\"chapter-2.xhtml\">甲 &lt;1&gt;</a><ol>"
                      "<li><a href=\"chapter-2.xhtml#section-1\">后记</a></li></ol></li>"
                      "<li><a href=\"chapter-3.xhtml\">无标题节</a></li>"));
    for(size_t i=0;i<3;i++) {
        char path[40],manifest[80];
        snprintf(path,sizeof path,"chapter-%zu.xhtml",i+1);
        snprintf(manifest,sizeof manifest,"id=\"chapter-%zu\" href=\"%s\"",i+1,path);
        char *page=read_text(&book,path);
        assert(strstr(opf,manifest) && strstr(page,chapters[i].xhtml_body));
        free(page);
    }
    const CeBundleEntry *cover=&book.entries[book.count-1];
    assert(!strcmp(cover->name,COVER) && cover->size==sizeof image_png && !memcmp(cover->data,image_png,sizeof image_png));
    free(opf); free(nav); ce_bundle_free(&book);

    book=collection(title,chapters,3,"2026-12-02T02:00:00Z",assets,1,other);
    assert(!strcmp(original,other)); ce_bundle_free(&book);
    book=collection("New title",chapters,3,date,assets,2,other);
    assert(strcmp(original,other)); ce_bundle_free(&book);
    CeEpubChapter reordered[]={chapters[1],chapters[0],chapters[2]};
    book=collection(title,reordered,3,date,assets,2,other);
    assert(strcmp(original,other));
    char *first=read_text(&book,"chapter-1.xhtml");
    assert(strstr(first,"second chapter")); free(first); ce_bundle_free(&book);
    reordered[0]=chapters[0]; reordered[1]=chapters[1]; reordered[2].title="New chapter title";
    book=collection(title,reordered,3,date,assets,2,other);
    assert(strcmp(original,other)); ce_bundle_free(&book);
    reordered[2]=chapters[2]; reordered[2].xhtml_body="<p>正文已改变</p>";
    book=collection(title,reordered,3,date,assets,2,other);
    assert(strcmp(original,other)); ce_bundle_free(&book);

    invalid_collection(NULL,0,NULL,0);
    invalid_collection(chapters,0,NULL,0);
    invalid_collection(chapters,CE_BUNDLE_MAX_ENTRIES,NULL,0);
    invalid_collection(chapters,3,NULL,1);
    invalid_collection(chapters,3,NULL,0);
    invalid_collection(chapters,3,assets,CE_BUNDLE_MAX_ENTRIES+1);
    copy[0]^=1;
    invalid_collection(chapters,3,assets,2);
    assets[1].size=CE_BUNDLE_MAX_BYTES+1;
    invalid_collection(chapters,3,assets,2);
    reordered[2].title="";
    invalid_collection(reordered,3,assets,1);
    reordered[2].title="\x01";
    invalid_collection(reordered,3,assets,1);
    reordered[2].title=chapters[2].title; reordered[2].xhtml_body="<p>";
    invalid_collection(reordered,3,assets,1);
    reordered[2].xhtml_body="<h2 id=\"section-2\">missing section one</h2>";
    invalid_collection(reordered,3,assets,1);
}

int main(void) {
    char error[256];
    CeDocument *doc=ce_document_new();
    assert(doc);
    const char *date="2024-02-29T23:59:59Z";
    const char *title="潮汐 <Tides> & 风";
    const char *html="<h2>甲 &amp; 乙</h2><p>opening</p><h5></h5><h3>Next</h3><h1>End</h1>";
    assert(ce_document_import(doc,html,CE_FORMAT_HTML,error,sizeof error));
    char *body=ce_document_publish(doc,CE_PUBLISH_XHTML,NULL,NULL,error,sizeof error);
    assert(body && strstr(body,"id=\"section-4\""));
    unsigned char *zip=NULL;
    size_t size=0;
    assert(ce_epub_export(doc,title,body,date,NULL,0,&zip,&size,error,sizeof error));
    /* OCF identification is readable in the first local header, with neither
     * compression nor an extra field. The media type has no newline/BOM. */
    assert(size>=58 && !memcmp(zip,"PK\x03\x04",4) && !zip[8] && !zip[9]);
    assert(zip[26]==8 && !zip[27] && !zip[28] && !zip[29]);
    assert(!memcmp(zip+30,"mimetypeapplication/epub+zip",28));
    CeBundle bundle={0};
    assert(ce_bundle_read(zip,size,&bundle,error,sizeof error) && bundle.count==5);
    free(zip);
    char *nav=read_text(&bundle,"nav.xhtml"),*opf=read_text(&bundle,"package.opf");
    char *page=read_text(&bundle,"manuscript.xhtml"),*container=read_text(&bundle,"META-INF/container.xml");
    assert(strstr(container,"full-path=\"package.opf\""));
    assert(strstr(page,body) && strstr(page,"<title>潮汐 &lt;Tides&gt; &amp; 风</title>"));
    assert(strstr(opf,"<dc:title>潮汐 &lt;Tides&gt; &amp; 风</dc:title>"));
    assert(strstr(opf,date) && strstr(opf,"properties=\"nav\"") && strstr(opf,"<itemref idref=\"article\""));
    assert(strstr(nav,"section-1\">甲 &amp; 乙</a><ol><li>") &&
           strstr(nav,"section-2\">第 2 节</a></li><li>") &&
           strstr(nav,"section-3\">Next</a></li></ol></li><li>") &&
           strstr(nav,"section-4\">End</a></li></ol>"));
    ce_bundle_free(&bundle); free(nav); free(opf); free(page); free(container); free(body);

    assert(ce_document_import(doc,"Plain manuscript",CE_FORMAT_TEXT,error,sizeof error));
    body=ce_document_publish(doc,CE_PUBLISH_XHTML,NULL,NULL,error,sizeof error); assert(body);
    assert(ce_epub_export(doc,title,body,date,NULL,0,&zip,&size,error,sizeof error));
    assert(ce_bundle_read(zip,size,&bundle,error,sizeof error));
    nav=read_text(&bundle,"nav.xhtml");
    assert(strstr(nav,"href=\"manuscript.xhtml\">潮汐 &lt;Tides&gt; &amp; 风</a>") && !strstr(nav,"#section-"));
    free(nav); free(zip); ce_bundle_free(&bundle);
    invalid_export(doc,"illegal\x01",body,date,NULL,0);
    invalid_export(doc,title,"<p>broken & XML</p>",date,NULL,0);
    invalid_export(doc,title,body,"2025-02-29T00:00:00Z",NULL,0);
    const CeBundleEntry bad={"assets/../book.png",(const unsigned char *)"x",1};
    invalid_export(doc,title,body,date,&bad,1);
    free(body); ce_document_free(doc);
    test_collection();
    puts("EPUB package, nested navigation, empty heading, fallbacks and rejection cases passed");
    return 0;
}
