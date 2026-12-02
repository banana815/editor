#include "epub_export.h"
#include "citation_digest.h"
#include "document_outline.h"
#include "note_store.h"
#include "publish_buffer.h"
#include "writing_stats.h"
#include <expat.h>
#include <stdio.h>

static const char container_xml[] =
    "<container xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\" version=\"1.0\">"
    "<rootfiles><rootfile full-path=\"package.opf\" media-type=\"application/oebps-package+xml\"/>"
    "</rootfiles></container>";

static bool reject(char *error,size_t capacity,const char *message) {
    if(error && capacity) snprintf(error,capacity,"%s",message);
    return false;
}

static bool utc_timestamp(const char *s) {
    const char *pattern="0000-00-00T00:00:00Z";
    if(!s || strlen(s)!=strlen(pattern)) return false;
    for(size_t i=0;pattern[i];i++) {
        if(pattern[i]=='0' ? s[i]<'0' || s[i]>'9' : s[i]!=pattern[i]) return false;
    }
    unsigned year,month,day,hour,minute,second;
    if(sscanf(s,"%4u-%2u-%2uT%2u:%2u:%2uZ",&year,&month,&day,&hour,&minute,&second)!=6 ||
       !year || !month || month>12 || hour>23 || minute>59 || second>59) return false;
    static const unsigned days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    bool leap=year%4==0 && (year%100!=0 || year%400==0);
    return day>0 && day<=days[month-1]+(month==2 && leap);
}

/* Insert a bounded text node. Expat subsequently validates the UTF-8 and
 * XML characters in the complete generated document. */
static void xml_text(PublishBuffer *b,const char *s,size_t length) {
    size_t start=0;
    for(size_t i=0;i<length;i++) {
        const char *entity=s[i]=='&'?"&amp;":s[i]=='<'?"&lt;":s[i]=='>'?"&gt;":NULL;
        if(entity) {
            putn(b,s+start,i-start);
            puts_b(b,entity);
            start=i+1;
        }
    }
    putn(b,s+start,length-start);
}

static bool well_formed(const PublishBuffer *b) {
    if(b->failed) return false;
    XML_Parser xml=XML_ParserCreateNS("UTF-8",'|');
    if(!xml) return false;
    bool valid=XML_Parse(xml,b->data,(int)b->size,XML_TRUE)==XML_STATUS_OK;
    XML_ParserFree(xml);
    return valid;
}

static void page_start(PublishBuffer *b,const char *title) {
    puts_b(b,"<html xmlns=\"http://www.w3.org/1999/xhtml\" xmlns:epub=\"http://www.idpf.org/2007/ops\""
             " xml:lang=\"und\" lang=\"und\"><head><title>");
    xml_text(b,title,strlen(title));
    puts_b(b,"</title><style>img{max-width:100%;height:auto}pre{white-space:pre-wrap}</style></head><body>");
}

static void nav_list(PublishBuffer *nav,const CeOutline *outline,const char *text,
                     size_t parent,size_t *next) {
    /* The outline limits this recursion to H1–H6 even when levels are skipped. */
    puts_b(nav,"<ol>");
    while(*next<outline->count && outline->entries[*next].parent==parent && !nav->failed) {
        size_t index=(*next)++;
        const CeOutlineEntry *entry=&outline->entries[index];
        char target[96];
        snprintf(target,sizeof target,"<li><a href=\"manuscript.xhtml#section-%zu\">",index+1);
        puts_b(nav,target);
        const char *heading=text+entry->start;
        size_t length=entry->end-entry->start;
        if(ce_writing_characters(heading,length)) xml_text(nav,heading,length);
        else {
            char fallback[64];
            snprintf(fallback,sizeof fallback,"第 %zu 节",index+1);
            puts_b(nav,fallback);
        }
        puts_b(nav,"</a>");
        if(entry->children) nav_list(nav,outline,text,index,next);
        puts_b(nav,"</li>");
    }
    puts_b(nav,"</ol>");
}

static bool make_navigation(PublishBuffer *nav,const CeDocument *doc,const char *title) {
    CeOutline outline={0};
    if(!ce_outline_build(doc,&outline)) return false;
    page_start(nav,"目录");
    puts_b(nav,"<nav epub:type=\"toc\" id=\"toc\"><h1 xml:lang=\"zh\">目录</h1>");
    if(outline.count) {
        size_t next=0;
        nav_list(nav,&outline,ce_document_text(doc),SIZE_MAX,&next);
    } else {
        puts_b(nav,"<ol><li><a href=\"manuscript.xhtml\">");
        xml_text(nav,title,strlen(title));
        puts_b(nav,"</a></li></ol>");
    }
    puts_b(nav,"</nav></body></html>");
    ce_outline_free(&outline);
    return !nav->failed;
}

static bool make_package(PublishBuffer *opf,const char *title,const char *body,const char *stamp,
                         const CeBundleEntry *assets,size_t count,char *error,size_t capacity) {
    /* The serialized body already identifies each image by its content digest. */
    CeCitationDigest digest;
    char hex[CE_CITATION_DIGEST_HEX_CAPACITY];
    ce_citation_digest_init(&digest);
    if(!ce_citation_digest_field(&digest,title,strlen(title),error,capacity) ||
       !ce_citation_digest_field(&digest,body,strlen(body),error,capacity) ||
       !ce_citation_digest_final_hex(&digest,hex,error,capacity)) return false;
    puts_b(opf,"<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"book-id\">"
               "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:identifier id=\"book-id\">notelab-sha256-");
    puts_b(opf,hex);
    puts_b(opf,"</dc:identifier><dc:title>");
    xml_text(opf,title,strlen(title));
    puts_b(opf,"</dc:title><dc:language>und</dc:language><meta property=\"dcterms:modified\">");
    puts_b(opf,stamp);
    puts_b(opf,"</meta></metadata><manifest>"
               "<item id=\"article\" href=\"manuscript.xhtml\" media-type=\"application/xhtml+xml\"/>"
               "<item id=\"nav\" href=\"nav.xhtml\" properties=\"nav\" media-type=\"application/xhtml+xml\"/>");
    for(size_t i=0;i<count;i++) {
        const char *path=assets[i].name;
        if(!path || strncmp(path,"assets/",7) || !note_store_valid_asset_name(path+7) ||
           !assets[i].data || !assets[i].size)
            return reject(error,capacity,"EPUB 图片路径或数据无效");
        const char *ext=strrchr(path,'.');
        const char *mime=!strcmp(ext,".jpg")?"image/jpeg":!strcmp(ext,".png")?"image/png":NULL;
        if(!mime) return reject(error,capacity,"EPUB 图片须为 PNG 或 JPEG");
        char item[192];
        snprintf(item,sizeof item,"<item id=\"image-%zu\" href=\"%s\" media-type=\"%s\"/>",i+1,path,mime);
        puts_b(opf,item);
    }
    puts_b(opf,"</manifest><spine><itemref idref=\"article\"/></spine></package>");
    return !opf->failed || reject(error,capacity,"EPUB 清单过大或内存不足");
}

static CeBundleEntry text_entry(const char *name,const char *text) {
    return (CeBundleEntry){name,(const unsigned char *)text,strlen(text)};
}

bool ce_epub_export(const CeDocument *doc,const char *title,const char *xhtml_body,
                    const char *modified_utc,const CeBundleEntry *assets,size_t asset_count,
                    unsigned char **out,size_t *size,char *error,size_t capacity) {
    enum { fixed_entries=5 };
    if(!doc || !title || !*title || !xhtml_body || !out || !size || !utc_timestamp(modified_utc) ||
       asset_count>CE_BUNDLE_MAX_ENTRIES-fixed_entries || (asset_count && !assets))
        return reject(error,capacity,"EPUB 出版信息无效");
    if(strlen(title)>CE_PUBLISH_LIMIT || strlen(xhtml_body)>CE_PUBLISH_LIMIT)
        return reject(error,capacity,"EPUB 文稿超过大小限制");
    PublishBuffer article={0},nav={0},opf={0};
    page_start(&article,title);
    puts_b(&article,xhtml_body);
    puts_b(&article,"</body></html>");
    bool ok=make_navigation(&nav,doc,title) && well_formed(&nav) && well_formed(&article);
    if(!ok) reject(error,capacity,"EPUB 文稿或目录无法生成为有效 XHTML");
    if(ok) ok=make_package(&opf,title,xhtml_body,modified_utc,assets,asset_count,error,capacity);
    if(ok) {
        size_t count=fixed_entries+asset_count;
        CeBundleEntry *entries=malloc(count*sizeof *entries);
        if(!entries) ok=reject(error,capacity,"内存不足，无法生成 EPUB");
        else {
            entries[0]=text_entry("mimetype","application/epub+zip");
            entries[1]=text_entry("META-INF/container.xml",container_xml);
            entries[2]=text_entry("package.opf",opf.data);
            entries[3]=text_entry("nav.xhtml",nav.data);
            entries[4]=text_entry("manuscript.xhtml",article.data);
            if(asset_count) memcpy(entries+fixed_entries,assets,asset_count*sizeof *assets);
            ok=ce_bundle_write(entries,count,out,size,error,capacity);
            free(entries);
        }
    }
    free(article.data); free(nav.data); free(opf.data);
    return ok;
}
