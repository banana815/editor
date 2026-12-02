#include "epub_export.h"
#include "citation_digest.h"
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

typedef struct {
    char path[40], id[32];
    PublishBuffer body;
} EpubPage;

static int asset_order(const void *left,const void *right) {
    const CeBundleEntry *a=left,*b=right;
    return strcmp(a->name,b->name);
}

typedef struct {
    XML_Parser parser;
    PublishBuffer *nav,label;
    const char *path;
    const CeBundleEntry *assets;
    size_t asset_count;
    bool sorted_assets;
    size_t count,depth;
    unsigned levels[6],active;
} EpubNavigation;

#define XHTML_NAME(local) "http://www.w3.org/1999/xhtml|" local

static unsigned heading_level(const char *name) {
    const char prefix[]=XHTML_NAME("h");
    if(strncmp(name,prefix,sizeof prefix-1)) return 0;
    const char *digit=name+sizeof prefix-1;
    return digit[0]>='1' && digit[0]<='6' && digit[1]==0?(unsigned)(digit[0]-'0'):0;
}

static const char *attribute(const char **attributes,const char *name) {
    for(size_t i=0;attributes[i];i+=2) if(!strcmp(attributes[i],name)) return attributes[i+1];
    return NULL;
}

static bool image_in_manifest(const EpubNavigation *n,const char *src) {
    if(!src) return false;
    if(n->sorted_assets) {
        CeBundleEntry key={.name=src};
        return bsearch(&key,n->assets,n->asset_count,sizeof key,asset_order)!=NULL;
    }
    for(size_t i=0;i<n->asset_count;i++) if(!strcmp(src,n->assets[i].name)) return true;
    return false;
}

static void XMLCALL start_heading(void *context,const char *name,const char **attr) {
    EpubNavigation *n=context;
    if(!strcmp(name,XHTML_NAME("img"))) {
        if(!image_in_manifest(n,attribute(attr,"src"))) XML_StopParser(n->parser,XML_FALSE);
        return;
    }
    if(n->active && !strcmp(name,XHTML_NAME("br"))) {
        if(!puts_b(&n->label,"\n")) XML_StopParser(n->parser,XML_FALSE);
        return;
    }
    unsigned level=heading_level(name);
    if(!level) return;
    if(n->active) { XML_StopParser(n->parser,XML_FALSE); return; }
    const char *id=attribute(attr,"id");
    /* Only document headings get section-N IDs from CE_PUBLISH_XHTML.
     * Other headings can be part of a regenerated citation/bibliography. */
    if(!id || strncmp(id,"section-",8)) return;
    char expected[40];
    snprintf(expected,sizeof expected,"section-%zu",n->count+1);
    if(strcmp(id,expected)) { XML_StopParser(n->parser,XML_FALSE); return; }
    size_t previous_depth=n->depth;
    while(n->depth && n->levels[n->depth-1]>=level) {
        puts_b(n->nav,"</li>");
        n->depth--;
        if(n->depth && n->levels[n->depth-1]>=level) puts_b(n->nav,"</ol>");
    }
    if(n->depth==previous_depth) puts_b(n->nav,"<ol>");
    n->levels[n->depth++]=level;
    n->active=level;
    n->count++;
    n->label.size=0;
    puts_b(n->nav,"<li><a href=\"");
    puts_b(n->nav,n->path);
    puts_b(n->nav,"#");
    puts_b(n->nav,id);
    puts_b(n->nav,"\">");
    if(n->nav->failed) XML_StopParser(n->parser,XML_FALSE);
}

static void XMLCALL heading_text(void *context,const char *text,int length) {
    EpubNavigation *n=context;
    if(n->active && !putn(&n->label,text,(size_t)length)) XML_StopParser(n->parser,XML_FALSE);
}

static void XMLCALL end_heading(void *context,const char *name) {
    EpubNavigation *n=context;
    if(!n->active || heading_level(name)!=n->active) return;
    if(ce_writing_characters(n->label.data,n->label.size)) xml_text(n->nav,n->label.data,n->label.size);
    else {
        char fallback[64];
        snprintf(fallback,sizeof fallback,"第 %zu 节",n->count);
        puts_b(n->nav,fallback);
    }
    puts_b(n->nav,"</a>");
    n->active=0;
    if(n->nav->failed) XML_StopParser(n->parser,XML_FALSE);
}

static void title_link(PublishBuffer *nav,const char *path,const char *title) {
    puts_b(nav,"<li><a href=\"");
    puts_b(nav,path);
    puts_b(nav,"\">");
    xml_text(nav,title,strlen(title));
    puts_b(nav,"</a>");
}

static bool chapter_navigation(PublishBuffer *nav,const EpubPage *page,const char *title,bool collection,
                               const CeBundleEntry *assets,size_t asset_count) {
    if(nav->failed || page->body.failed) return false;
    EpubNavigation n={.parser=XML_ParserCreateNS("UTF-8",'|'),.nav=nav,.path=page->path,
                      .assets=assets,.asset_count=asset_count,.sorted_assets=collection};
    if(!n.parser) return false;
    if(collection) title_link(nav,page->path,title);
    XML_SetUserData(n.parser,&n);
    XML_SetElementHandler(n.parser,start_heading,end_heading);
    XML_SetCharacterDataHandler(n.parser,heading_text);
    bool ok=true;
    for(size_t offset=0;ok && offset<page->body.size;) {
        size_t chunk=page->body.size-offset;
        if(chunk>32768) chunk=32768;
        ok=XML_Parse(n.parser,page->body.data+offset,(int)chunk,offset+chunk==page->body.size)==XML_STATUS_OK;
        offset+=chunk;
    }
    XML_ParserFree(n.parser);
    free(n.label.data);
    if(!ok) return false;
    for(size_t i=0;i<n.depth;i++) puts_b(nav,"</li></ol>");
    if(collection) puts_b(nav,"</li>");
    else if(!n.count) {
        puts_b(nav,"<ol>");
        title_link(nav,page->path,title);
        puts_b(nav,"</li></ol>");
    }
    return !nav->failed;
}

static const char *asset_type(const CeBundleEntry *asset) {
    if(!asset->name || strncmp(asset->name,"assets/",7) ||
       !note_store_valid_asset_name(asset->name+7) || !asset->data || !asset->size) return NULL;
    const char *extension=strrchr(asset->name,'.');
    return !strcmp(extension,".png")?"image/png":!strcmp(extension,".jpg")?"image/jpeg":NULL;
}

/* Compact an owned table of borrowed resources. Validate sizes before any
 * byte comparison. Only unique files contribute to the publication budget. */
static bool prepare_assets(CeBundleEntry *table,size_t *count,size_t *bytes,bool collection,
                           char *error,size_t capacity) {
    for(size_t i=0;i<*count;i++)
        if(!asset_type(&table[i]) || table[i].size>CE_BUNDLE_MAX_BYTES)
            return reject(error,capacity,"EPUB 图片路径、格式或大小无效");
    if(collection && *count>1) qsort(table,*count,sizeof *table,asset_order);
    size_t unique=0;
    for(size_t i=0;i<*count;i++) {
        const CeBundleEntry *file=&table[i];
        if(collection && unique && !strcmp(table[unique-1].name,file->name)) {
            const CeBundleEntry *prior=&table[unique-1];
            if(prior->size!=file->size || (prior->data!=file->data && memcmp(prior->data,file->data,file->size)))
                return reject(error,capacity,"EPUB 中同名图片的内容不一致");
            continue;
        }
        if(file->size>CE_BUNDLE_MAX_BYTES-*bytes) return reject(error,capacity,"EPUB 图片总量超过大小限制");
        *bytes+=file->size;
        table[unique++]=*file;
    }
    *count=unique;
    return true;
}

static void make_package(PublishBuffer *opf,const char *title,const char *hex,const char *stamp,
                         const EpubPage *pages,size_t count,const CeBundleEntry *assets,size_t asset_count) {
    puts_b(opf,"<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"book-id\">"
               "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:identifier id=\"book-id\">notelab-sha256-");
    puts_b(opf,hex);
    puts_b(opf,"</dc:identifier><dc:title>");
    xml_text(opf,title,strlen(title));
    puts_b(opf,"</dc:title><dc:language>und</dc:language><meta property=\"dcterms:modified\">");
    puts_b(opf,stamp);
    puts_b(opf,"</meta></metadata><manifest>");
    char item[224];
    for(size_t i=0;i<count;i++) {
        snprintf(item,sizeof item,"<item id=\"%s\" href=\"%s\" media-type=\"application/xhtml+xml\"/>",pages[i].id,pages[i].path);
        puts_b(opf,item);
    }
    puts_b(opf,"<item id=\"nav\" href=\"nav.xhtml\" properties=\"nav\" media-type=\"application/xhtml+xml\"/>");
    for(size_t i=0;i<asset_count;i++) {
        snprintf(item,sizeof item,"<item id=\"image-%zu\" href=\"%s\" media-type=\"%s\"/>",i+1,assets[i].name,asset_type(&assets[i]));
        puts_b(opf,item);
    }
    puts_b(opf,"</manifest><spine>");
    for(size_t i=0;i<count;i++) {
        snprintf(item,sizeof item,"<itemref idref=\"%s\"/>",pages[i].id);
        puts_b(opf,item);
    }
    puts_b(opf,"</spine></package>");
}

static CeBundleEntry text_entry(const char *name,const char *text) {
    return (CeBundleEntry){name,(const unsigned char *)text,strlen(text)};
}

static bool build_book(const char *title,const CeEpubChapter *chapters,size_t count,const char *stamp,
                       const CeBundleEntry *assets,size_t asset_count,bool collection,
                       unsigned char **out,size_t *size,char *error,size_t capacity) {
    enum { fixed=4 };
    if(!title || !*title || !chapters || !count || !out || !size || !utc_timestamp(stamp) ||
       count>CE_BUNDLE_MAX_ENTRIES-fixed || asset_count>CE_BUNDLE_MAX_ENTRIES ||
       (asset_count && !assets) || strlen(title)>CE_PUBLISH_LIMIT)
        return reject(error,capacity,"EPUB 出版信息无效或超过限制");
    EpubPage *pages=calloc(count,sizeof *pages);
    CeBundleEntry *entries=calloc(fixed+count+asset_count,sizeof *entries);
    if(!pages || !entries) {
        free(entries); free(pages); return reject(error,capacity,"内存不足，无法生成 EPUB");
    }
    PublishBuffer nav={0},opf={0};
    CeBundleEntry *images=entries+fixed+count;
    if(asset_count) memcpy(images,assets,asset_count*sizeof *assets);
    size_t bytes=0;
    bool ok=prepare_assets(images,&asset_count,&bytes,collection,error,capacity);
    if(ok && asset_count>CE_BUNDLE_MAX_ENTRIES-fixed-count) ok=reject(error,capacity,"EPUB 文件过多");
    CeCitationDigest digest;
    ce_citation_digest_init(&digest);
    if(ok && collection) {
        const char *domain="notelab-epub-collection-v1";
        ok=ce_citation_digest_field(&digest,domain,strlen(domain),error,capacity);
    }
    if(ok) ok=ce_citation_digest_field(&digest,title,strlen(title),error,capacity);
    page_start(&nav,"目录");
    puts_b(&nav,"<nav epub:type=\"toc\" id=\"toc\"><h1 xml:lang=\"zh\">目录</h1>");
    if(collection) puts_b(&nav,"<ol>");
    for(size_t i=0;ok && i<count;i++) {
        const CeEpubChapter *chapter=&chapters[i];
        if(!chapter->title || !*chapter->title || !chapter->xhtml_body) {
            ok=reject(error,capacity,"EPUB 章节缺少标题或正文");
            break;
        }
        size_t title_size=strlen(chapter->title),body_size=strlen(chapter->xhtml_body);
        if(title_size>CE_PUBLISH_LIMIT || body_size>CE_PUBLISH_LIMIT || body_size>CE_BUNDLE_MAX_BYTES-bytes) {
            ok=reject(error,capacity,"EPUB 文稿超过大小限制");
            break;
        }
        EpubPage *page=&pages[i];
        if(collection) {
            snprintf(page->id,sizeof page->id,"chapter-%zu",i+1);
            snprintf(page->path,sizeof page->path,"chapter-%zu.xhtml",i+1);
            ok=ce_citation_digest_field(&digest,chapter->title,title_size,error,capacity);
        } else {
            strcpy(page->id,"article");
            strcpy(page->path,"manuscript.xhtml");
        }
        if(!ok || !ce_citation_digest_field(&digest,chapter->xhtml_body,body_size,error,capacity)) { ok=false; break; }
        page_start(&page->body,chapter->title);
        putn(&page->body,chapter->xhtml_body,body_size);
        puts_b(&page->body,"</body></html>");
        if(!chapter_navigation(&nav,page,chapter->title,collection,images,asset_count)) {
            ok=reject(error,capacity,"EPUB 章节的 XHTML、目录或图片引用无效");
            break;
        }
        if(page->body.size>CE_BUNDLE_MAX_BYTES-bytes) {
            ok=reject(error,capacity,"EPUB 文稿超过大小限制");
            break;
        }
        bytes+=page->body.size;
        entries[fixed+i]=text_entry(page->path,page->body.data);
    }
    if(collection) puts_b(&nav,"</ol>");
    puts_b(&nav,"</nav></body></html>");
    char hex[CE_CITATION_DIGEST_HEX_CAPACITY];
    if(ok) ok=ce_citation_digest_final_hex(&digest,hex,error,capacity);
    if(ok) {
        make_package(&opf,title,hex,stamp,pages,count,images,asset_count);
        if(!well_formed(&nav) || !well_formed(&opf)) ok=reject(error,capacity,"EPUB 标题或目录无效");
    }
    if(ok) {
        entries[0]=text_entry("mimetype","application/epub+zip");
        entries[1]=text_entry("META-INF/container.xml",container_xml);
        entries[2]=text_entry("package.opf",opf.data);
        entries[3]=text_entry("nav.xhtml",nav.data);
        ok=ce_bundle_write(entries,fixed+count+asset_count,out,size,error,capacity);
    }
    for(size_t i=0;i<count;i++) free(pages[i].body.data);
    free(entries); free(pages); free(nav.data); free(opf.data);
    return ok;
}

bool ce_epub_export_book(const char *title,const CeEpubChapter *chapters,size_t chapter_count,
                         const char *modified_utc,const CeBundleEntry *assets,size_t asset_count,
                         unsigned char **out,size_t *size,char *error,size_t capacity) {
    return build_book(title,chapters,chapter_count,modified_utc,assets,asset_count,true,out,size,error,capacity);
}

bool ce_epub_export(const CeDocument *doc,const char *title,const char *xhtml_body,
                    const char *modified_utc,const CeBundleEntry *assets,size_t asset_count,
                    unsigned char **out,size_t *size,char *error,size_t capacity) {
    if(!doc) return reject(error,capacity,"EPUB 文稿无效");
    CeEpubChapter chapter={title,xhtml_body};
    return build_book(title,&chapter,1,modified_utc,assets,asset_count,false,out,size,error,capacity);
}
