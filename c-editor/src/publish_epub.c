#include "publish_epub.h"
#include "publish_internal.h"
#include "writing_internal.h"
#include "bundle_archive.h"
#include "citation_digest.h"
#include "image_publish.h"
#include "cJSON.h"
#include <expat.h>
#include <stdio.h>
#include <time.h>

static const char container_xml[]=
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\"><rootfiles>"
    "<rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/>"
    "</rootfiles></container>";
typedef struct { char source[69]; const char *href; } ImageLink;
typedef struct {
    CeBundle files;
    size_t allocated, archive_size, image_count;
    ImageLink *links;
    size_t link_count, link_capacity;
    PublishBuffer manifest, spine, nav;
    CeImageStore *images;
    CeCitationDigest identity;
    char *error;
    size_t capacity;
} Epub;
static bool fail(Epub *book,const char *message) {
    if(book->error && book->capacity) snprintf(book->error,book->capacity,"%s",message);
    return false;
}
static char *copy_text(const char *text) {
    size_t length=strlen(text)+1;
    char *copy=malloc(length);
    if(copy) memcpy(copy,text,length);
    return copy;
}
/* Takes ownership even on failure. Include both ZIP headers in the running
 * budget before retaining the next chapter or illustration. */
static bool add_file(Epub *book,const char *path,void *data,size_t size) {
    size_t overhead=76+2*strlen(path);
    size_t remaining=CE_BUNDLE_MAX_BYTES-book->archive_size;
    if(!data) return fail(book,"Out of memory preparing EPUB");
    if(book->files.count>=CE_BUNDLE_MAX_ENTRIES || overhead>remaining || size>remaining-overhead) {
        free(data); return fail(book,"EPUB exceeds 128 MiB or 10,000 entries");
    }
    if(book->files.count==book->allocated) {
        size_t next=book->allocated?book->allocated*2:16;
        CeBundleEntry *entries=realloc(book->files.entries,next*sizeof *entries);
        if(!entries) { free(data); return fail(book,"Out of memory preparing EPUB directory"); }
        book->files.entries=entries; book->allocated=next;
    }
    char *name=copy_text(path);
    if(!name) { free(data); return fail(book,"Out of memory copying EPUB path"); }
    book->files.entries[book->files.count++]=(CeBundleEntry){name,data,size};
    book->archive_size+=overhead+size;
    return true;
}
static bool add_buffer(Epub *book,const char *path,PublishBuffer *b) {
    if(b->failed) return fail(book,"EPUB text is too large or memory is exhausted");
    char *data=b->data;
    b->data=NULL;
    return add_file(book,path,data,b->size);
}
static bool valid_xml(Epub *book,const char *path,const PublishBuffer *b) {
    if(b->failed || !b->data) return fail(book,"EPUB XML is too large or memory is exhausted");
    XML_Parser parser=XML_ParserCreateNS("UTF-8",'\x1f');
    if(!parser) return fail(book,"Out of memory validating EPUB XML");
    bool ok=XML_Parse(parser,b->data,(int)b->size,XML_TRUE)==XML_STATUS_OK;
    if(!ok && book->error && book->capacity) snprintf(book->error,book->capacity,
        "%s: invalid XML at line %llu: %s",path,(unsigned long long)XML_GetCurrentLineNumber64(parser),
        XML_ErrorString(XML_GetErrorCode(parser)));
    XML_ParserFree(parser);
    return ok;
}
/* BCP 47 well-formed subtag sequences. No registry or locale-dependent
 * lookup is needed. Keep the caller's capitalization in the publication. */
static bool valid_language(const char *language) {
    static const char alpha[]="abcdefghijklmnopqrstuvwxyz",digits[]="0123456789";
    static const char *const grandfathered[]={"en-gb-oed","i-ami","i-bnn","i-default","i-enochian",
        "i-hak","i-klingon","i-lux","i-mingo","i-navajo","i-pwn","i-tao","i-tay","i-tsu",
        "sgn-be-fr","sgn-be-nl","sgn-ch-de"};
    char tag[256],*part[128];
    size_t length=strlen(language),count=1;
    if(!length || length>=sizeof tag) return false;
    for(size_t i=0;i<=length;i++) {
        unsigned char c=(unsigned char)language[i];
        tag[i]=(char)(c>='A' && c<='Z'?c+('a'-'A'):c);
    }
    for(size_t i=0;i<sizeof grandfathered/sizeof *grandfathered;i++)
        if(!strcmp(tag,grandfathered[i])) return true;
    part[0]=tag;
    for(size_t i=0;i<length;i++) {
        if(tag[i]=='-') {
            if(!*part[count-1] || part[count-1]==tag+i || count==128) return false;
            tag[i]=0; part[count++]=tag+i+1;
        } else if(!strchr(alpha,tag[i]) && !strchr(digits,tag[i])) return false;
    }
    for(size_t i=0;i<count;i++) if(!*part[i] || strlen(part[i])>8) return false;
    if(!strcmp(part[0],"x")) return count>1;
    size_t primary=strlen(part[0]),i=1;
    if(primary<2 || strspn(part[0],alpha)!=primary) return false;
    if(primary<=3) while(i<count && i<=3 && strlen(part[i])==3 && strspn(part[i],alpha)==3) i++;
    if(i<count && strlen(part[i])==4 && strspn(part[i],alpha)==4) i++;
    if(i<count && ((strlen(part[i])==2 && strspn(part[i],alpha)==2) ||
                   (strlen(part[i])==3 && strspn(part[i],digits)==3))) i++;
    size_t variants=i;
    while(i<count && (strlen(part[i])>=5 || (strlen(part[i])==4 && strchr(digits,*part[i])))) {
        for(size_t j=variants;j<i;j++) if(!strcmp(part[j],part[i])) return false;
        i++;
    }
    bool used[128]={0};
    while(i<count && strlen(part[i])==1) {
        unsigned char singleton=(unsigned char)*part[i++];
        if(i==count || used[singleton]) return false;
        if(singleton=='x') return true;
        used[singleton]=true;
        if(strlen(part[i])<2) return false;
        while(i<count && strlen(part[i])>=2) i++;
    }
    return i==count;
}
static void xhtml_head(PublishBuffer *b,const char *title,const char *language) {
    puts_b(b,"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<html xmlns=\"http://www.w3.org/1999/xhtml\" "
             "xmlns:epub=\"http://www.idpf.org/2007/ops\" xml:lang=\"");
    xml_escape(b,language); puts_b(b,"\" lang=\""); xml_escape(b,language);
    puts_b(b,"\"><head><title>"); xml_escape(b,title);
    puts_b(b,"</title><link rel=\"stylesheet\" type=\"text/css\" href=\"style.css\"/></head><body>\n");
}
typedef struct {
    PublishBuffer *nav;
    const char *path;
    bool headings, h1, children;
} ChapterNav;
static bool nav_heading(void *context,int level,const char *id,const char *label) {
    ChapterNav *chapter=context;
    PublishBuffer *b=chapter->nav;
    if(!chapter->headings) { puts_b(b,"<ol>"); chapter->headings=true; }
    if(level==1 && chapter->h1) {
        if(chapter->children) puts_b(b,"</ol>");
        puts_b(b,"</li>"); chapter->children=false;
    } else if(level==2 && chapter->h1 && !chapter->children) {
        puts_b(b,"<ol>"); chapter->children=true;
    }
    puts_b(b,"<li><a href=\""); puts_b(b,chapter->path); puts_b(b,"#"); puts_b(b,id);
    puts_b(b,"\">"); xml_escape(b,label); puts_b(b,"</a>");
    if(level==1) chapter->h1=true;
    else puts_b(b,"</li>");
    return !b->failed;
}
static char *remember_image(Epub *book,const char *name,const char *href) {
    if(book->link_count==book->link_capacity) {
        if(book->link_count>=CE_BUNDLE_MAX_ENTRIES) { fail(book,"Too many source images"); return NULL; }
        size_t next=book->link_capacity?book->link_capacity*2:8;
        if(next>CE_BUNDLE_MAX_ENTRIES) next=CE_BUNDLE_MAX_ENTRIES;
        ImageLink *links=realloc(book->links,next*sizeof *links);
        if(!links) return NULL;
        book->links=links; book->link_capacity=next;
    }
    ImageLink *link=&book->links[book->link_count++];
    memcpy(link->source,name,sizeof link->source);
    link->href=href; /* Owned entry name outlives the lookup table. */
    return copy_text(href);
}
static char *image_url(void *context,const cJSON *node,char *error,size_t capacity) {
    Epub *book=context;
    const cJSON *attrs=cJSON_GetObjectItemCaseSensitive(node,"attrs");
    const cJSON *src=cJSON_GetObjectItemCaseSensitive(attrs,"src");
    const char *uri=cJSON_IsString(src)?src->valuestring:NULL;
    const char *name=ce_image_asset_name(uri);
    if(!name) { fail(book,"EPUB images must be managed local assets"); return NULL; }
    for(size_t i=0;i<book->link_count;i++)
        if(!strcmp(book->links[i].source,name)) return copy_text(book->links[i].href);
    bool bmp=!strcmp(name+65,"bmp");
    char path[88];
    snprintf(path,sizeof path,"OEBPS/assets/%s",name);
    const char *href=path+6;
    unsigned char *bytes=NULL,*pixels=NULL;
    size_t size=0;
    CeImageInfo info;
    if(!ce_image_publish_read(book->images,uri,&bytes,&size,&info,bmp?&pixels:NULL,error,capacity)) return NULL;
    if(bmp) {
        free(bytes); bytes=NULL;
        bool ok=ce_image_encode_png(pixels,info.width,info.height,&bytes,&size);
        free(pixels);
        if(!ok) { fail(book,"Cannot convert BMP illustration to EPUB PNG"); return NULL; }
        char hash[65];
        CeCitationDigest digest; ce_citation_digest_init(&digest);
        if(!ce_citation_digest_update(&digest,bytes,size,error,capacity) ||
           !ce_citation_digest_final_hex(&digest,hash,error,capacity)) { free(bytes); return NULL; }
        snprintf(path,sizeof path,"OEBPS/assets/%s.png",hash);
    }
    /* Different managed originals can encode the same published PNG. Verify
     * each original first, then reuse the manifested resource by output hash. */
    for(size_t i=0;i<book->files.count;i++) {
        const char *existing=book->files.entries[i].name;
        if(!strcmp(existing,path)) { free(bytes); return remember_image(book,name,existing+6); }
    }
    if(!add_file(book,path,bytes,size)) return NULL;
    char item[256];
    book->image_count++;
    snprintf(item,sizeof item,"<item id=\"image-%zu\" href=\"%s\" media-type=\"image/%s\"%s/>\n",
             book->image_count,href,!strcmp(name+65,"jpg")?"jpeg":"png",
             book->image_count==1?" properties=\"cover-image\"":"");
    return puts_b(&book->manifest,item)?remember_image(book,name,book->files.entries[book->files.count-1].name+6):NULL;
}
static bool add_chapter(Epub *book,const CePublishEpubChapter *chapter,size_t number,const char *title,
                        const char *lang,CePublishAtomHtml atom,void *context) {
    char path[56],item[160];
    snprintf(path,sizeof path,"OEBPS/chapter-%03zu.xhtml",number);
    const char *href=path+6;
    ChapterNav nav={.nav=&book->nav,.path=href};
    puts_b(nav.nav,"<li><a href=\""); puts_b(nav.nav,href); puts_b(nav.nav,"\">");
    xml_escape(nav.nav,title); puts_b(nav.nav,"</a>");
    char *body=ce_document_publish_xhtml(chapter->doc,atom,context,image_url,book,nav_heading,&nav,book->error,book->capacity);
    if(!body) return false;
    if(nav.children) puts_b(nav.nav,"</ol>");
    if(nav.h1) puts_b(nav.nav,"</li>");
    if(nav.headings) puts_b(nav.nav,"</ol>");
    puts_b(nav.nav,"</li>\n");
    PublishBuffer page={.limit=CE_BUNDLE_MAX_BYTES-book->archive_size};
    xhtml_head(&page,title,lang); puts_b(&page,body); free(body); puts_b(&page,"</body></html>");
    snprintf(item,sizeof item,"<item id=\"ch-%zu\" href=\"%s\" media-type=\"application/xhtml+xml\"/>\n",number,href);
    puts_b(&book->manifest,item);
    snprintf(item,sizeof item,"<itemref idref=\"ch-%zu\"/>\n",number); puts_b(&book->spine,item);
    bool ok=!book->manifest.failed && !book->spine.failed && !book->nav.failed &&
            valid_xml(book,path,&page) &&
            ce_citation_digest_field(&book->identity,page.data,page.size,book->error,book->capacity) &&
            add_buffer(book,path,&page);
    free(page.data);
    return ok;
}
static bool package_document(Epub *book,const char *title,const char *author,const char *lang) {
    char digest[65],modified[21];
    time_t now=time(NULL);
    if(now==(time_t)-1 || !ce_writing_utc_timestamp((int64_t)now,modified))
        return fail(book,"Cannot determine the EPUB modification time");
    if(!ce_citation_digest_final_hex(&book->identity,digest,book->error,book->capacity)) return false;
    PublishBuffer opf={.limit=CE_BUNDLE_MAX_BYTES-book->archive_size};
    puts_b(&opf,"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
          "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"pub-id\">"
          "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:identifier id=\"pub-id\">notelab-");
    puts_b(&opf,digest); puts_b(&opf,"</dc:identifier><dc:title>"); xml_escape(&opf,title);
    puts_b(&opf,"</dc:title><dc:language>"); xml_escape(&opf,lang); puts_b(&opf,"</dc:language>");
    if(*author) { puts_b(&opf,"<dc:creator>"); xml_escape(&opf,author); puts_b(&opf,"</dc:creator>"); }
    puts_b(&opf,"<meta property=\"dcterms:modified\">"); puts_b(&opf,modified);
    puts_b(&opf,"</meta></metadata><manifest>\n"
          "<item id=\"nav\" href=\"nav.xhtml\" media-type=\"application/xhtml+xml\" properties=\"nav\"/>\n"
          "<item id=\"css\" href=\"style.css\" media-type=\"text/css\"/>\n");
    puts_b(&opf,book->manifest.data); puts_b(&opf,"</manifest><spine>");
    puts_b(&opf,book->spine.data); puts_b(&opf,"</spine></package>");
    bool ok=valid_xml(book,"content.opf",&opf) && add_buffer(book,"OEBPS/content.opf",&opf);
    free(opf.data);
    return ok;
}
bool ce_publish_epub(const CePublishEpubChapter *chapters,size_t count,const CeEpubOptions *options,
                     CePublishAtomHtml atom,void *context,CeImageStore *images,
                     unsigned char **out,size_t *size,char *error,size_t capacity) {
    Epub book={.archive_size=22,.images=images,.error=error,.capacity=capacity};
    if(error && capacity) *error=0;
    if(!out || !size || !chapters || !count || count>CE_BUNDLE_MAX_ENTRIES-5)
        return fail(&book,"EPUB requires between 1 and 9,995 chapters and valid output pointers");
    const CeEpubOptions defaults={0};
    if(!options) options=&defaults;
    const char *title=options->title && *options->title?options->title:"Note Lab";
    const char *lang=options->language && *options->language?options->language:"zh-CN";
    const char *author=options->author?options->author:"";
    const char *preset=ce_publish_style_css(options->style),*custom=options->custom_css;
    if(!preset || !valid_language(lang)) return fail(&book,"Invalid EPUB style or language tag");
    if(custom && !ce_publish_style_validate_css(custom,strlen(custom),error,capacity)) return false;
    PublishBuffer css={0};
    puts_b(&css,preset);
    if(custom && *custom) { puts_b(&css,"\n"); puts_b(&css,custom); }
    ce_citation_digest_init(&book.identity);
    bool ok=ce_citation_digest_field(&book.identity,title,strlen(title),error,capacity) &&
            ce_citation_digest_field(&book.identity,author,strlen(author),error,capacity) &&
            add_file(&book,"mimetype",copy_text("application/epub+zip"),20) &&
            add_file(&book,"META-INF/container.xml",copy_text(container_xml),sizeof container_xml-1) &&
            add_buffer(&book,"OEBPS/style.css",&css);
    book.nav.limit=book.manifest.limit=book.spine.limit=CE_BUNDLE_MAX_BYTES;
    xhtml_head(&book.nav,title,lang);
    puts_b(&book.nav,"<nav epub:type=\"toc\" id=\"toc\"><h1>目录</h1><ol>\n");
    for(size_t i=0;ok && i<count;i++) {
        char fallback[40];
        snprintf(fallback,sizeof fallback,"第 %zu 章",i+1);
        const char *label=chapters[i].title;
        if(!label || !*label) label=count==1?title:fallback;
        ok=add_chapter(&book,&chapters[i],i+1,label,lang,atom,context);
    }
    if(ok) {
        puts_b(&book.nav,"</ol></nav></body></html>");
        ok=valid_xml(&book,"nav.xhtml",&book.nav) && add_buffer(&book,"OEBPS/nav.xhtml",&book.nav) &&
           package_document(&book,title,author,lang) && ce_bundle_write(book.files.entries,book.files.count,out,size,error,capacity);
    }
    if(!ok && error && capacity && !*error) fail(&book,"Out of memory or invalid content preparing EPUB");
    free(css.data); free(book.nav.data); free(book.manifest.data); free(book.spine.data); free(book.links);
    ce_bundle_free(&book.files);
    return ok;
}
