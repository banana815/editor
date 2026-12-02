#include "document_publish.h"
#include "epub_export.h"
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
    puts("EPUB package, nested navigation, empty heading, fallbacks and rejection cases passed");
    return 0;
}
