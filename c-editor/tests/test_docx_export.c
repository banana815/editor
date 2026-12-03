#include "docx_export.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const CeBundleEntry *part(const CeBundle *book,const char *name) {
    for(size_t i=0;i<book->count;i++)
        if(!strcmp(book->entries[i].name,name)) return &book->entries[i];
    assert(!"Missing Word package part");
    return NULL;
}
static char *xml(const CeBundle *book,const char *name) {
    const CeBundleEntry *file=part(book,name);
    char *copy=malloc(file->size+1); assert(copy);
    memcpy(copy,file->data,file->size); copy[file->size]=0; return copy;
}

static void rejected(const CeDocument *doc,const char *title) {
    char error[256]="";
    unsigned char sentinel=42,*bytes=&sentinel;
    size_t length=99;
    assert(!ce_docx_export(doc,NULL,title,NULL,NULL,&bytes,&length,error,sizeof error));
    assert(*error && bytes==&sentinel && length==99);
}

int main(void) {
    const char *source="{\"type\":\"doc\",\"content\":["
        "{\"type\":\"heading\",\"attrs\":{\"level\":2},\"content\":[{\"type\":\"text\",\"text\":\"草稿 & rain\"}]},"
        "{\"type\":\"paragraph\",\"attrs\":{\"textAlign\":\"right\"},\"content\":["
        "{\"type\":\"text\",\"text\":\"电子稿\",\"marks\":[{\"type\":\"bold\"},{\"type\":\"link\","
        "\"attrs\":{\"href\":\"https://example.org/read?a=4&b=5\"}}]},{\"type\":\"hardBreak\"},"
        "{\"type\":\"text\",\"text\":\"回章节\",\"marks\":[{\"type\":\"link\",\"attrs\":{\"href\":\"#section-1\"}}]}]},"
        "{\"type\":\"orderedList\",\"attrs\":{\"start\":7},\"content\":[{\"type\":\"listItem\",\"content\":["
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"Seventh\"}]}]}]}]}";
    char error[256]; unsigned char *bytes=NULL; size_t length=0;
    CeDocument *doc=ce_document_new();
    assert(doc && ce_document_import(doc,source,CE_FORMAT_JSON,error,sizeof error));
    char *original=ce_document_export_json(doc); assert(original);
    bool ok=ce_docx_export(doc,NULL,"风 & Tide",NULL,NULL,&bytes,&length,error,sizeof error);
    if(!ok) fprintf(stderr,"%s\n",error);
    assert(ok && length && bytes);
    CeBundle book={0};
    assert(ce_bundle_read(bytes,length,&book,error,sizeof error));
    assert(book.count==7);
    char *core=xml(&book,"docProps/core.xml"),*body=xml(&book,"word/document.xml");
    char *rels=xml(&book,"word/_rels/document.xml.rels"),*nums=xml(&book,"word/numbering.xml");
    assert(strstr(core,"风 &amp; Tide") && strstr(body,"草稿 &amp; rain") && strstr(body,"电子稿"));
    assert(strstr(body,"Heading2") && strstr(body,"<w:b") && strstr(body,"<w:br") && strstr(body,"<w:numPr>"));
    assert(strstr(body,"Section1") && strstr(body,"w:anchor=\"Section1\""));
    assert(strstr(rels,"https://example.org/read?a=4&amp;b=5") && strstr(rels,"TargetMode=\"External\""));
    assert(strstr(nums,"w:val=\"7\"") && !strstr(body,"<w:altChunk"));
    free(nums); free(rels); free(body); free(core); ce_bundle_free(&book); free(bytes);
    char *after=ce_document_export_json(doc); assert(after && !strcmp(original,after));
    free(after); free(original);
    rejected(doc,"无法表示\xef\xbf\xbe");
    assert(ce_document_import(doc,"{\"type\":\"doc\",\"content\":[{\"type\":\"zoteroCitationBlock\","
         "\"attrs\":{\"citationId\":\"legacy\",\"text\":\"伪缓存\"}}]}",CE_FORMAT_JSON,error,sizeof error));
    rejected(doc,"Missing citation snapshot");
    ce_document_free(doc);
    return 0;
}
