#include "publish_docx.h"
#include "bundle_archive.h"
#include "css_color.h"
#include "document_internal.h"
#include "document_table.h"
#include "image_publish.h"
#include "publish_internal.h"
#include "csl_unicode.h"
#include <stdarg.h>
#include <stdio.h>

#define W_NS "http://schemas.openxmlformats.org/wordprocessingml/2006/main"
#define R_NS "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
#define PKG_NS "http://schemas.openxmlformats.org/package/2006"
#define DRAW_NS "http://schemas.openxmlformats.org/drawingml/2006"
#define WORD_MIME "application/vnd.openxmlformats-officedocument.wordprocessingml."
#define XML_HEAD "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
#define PAGE_BREAK "<w:p><w:r><w:br w:type=\"page\"/></w:r></w:p>"

enum Part { TYPES, ROOT_RELS, CORE, DOCUMENT, STYLES, NUMBERING, DOC_RELS, FOOTNOTES, PART_COUNT };
static const char *const paths[PART_COUNT]={
    "[Content_Types].xml","_rels/.rels","docProps/core.xml","word/document.xml",
    "word/styles.xml","word/numbering.xml","word/_rels/document.xml.rels","word/footnotes.xml"
};
typedef struct {
    const char *asset; /* Borrowed from a section that outlives assembly. */
    char path[48];
    CeImageInfo info;
    unsigned char *bytes;
    size_t size, relationship;
} Media;
typedef struct {
    PublishBuffer xml[PART_COUNT];
    size_t remaining, relationships, lists, footnotes, drawings;
    Media *media;
    size_t media_count, media_capacity;
    CePublishAtomHtml atom;
    void *context;
    CeImageStore *images;
    char *error;
    size_t capacity;
} Docx;

static bool fail(Docx *d,const char *message) {
    if(d->error && d->capacity) snprintf(d->error,d->capacity,"%s",message);
    return false;
}
static bool putf(PublishBuffer *b,const char *format,...) {
    char text[512];
    va_list args;
    va_start(args,format);
    int n=vsnprintf(text,sizeof text,format,args);
    va_end(args);
    if(n<0 || (size_t)n>=sizeof text) { b->failed=true; return false; }
    return putn(b,text,(size_t)n);
}
/* The only path from user strings into XML. Numeric whitespace references
 * also preserve tabs and line endings in attributes through XML normalization. */
static bool escape(Docx *d,PublishBuffer *b,const char *s,size_t n) {
    size_t at=0,start=0;
    while(at<n) {
        size_t first=at;
        uint32_t cp=(unsigned char)s[at];
        if(cp<128) ++at;
        else if(ce_csl_unicode_next(s,n,&at,&cp)!=CE_CSL_UNICODE_OK)
            return fail(d,"DOCX text contains invalid UTF-8");
        const char *entity=NULL;
        switch(cp) {
        case '&': entity="&amp;"; break;
        case '<': entity="&lt;"; break;
        case '>': entity="&gt;"; break;
        case '"': entity="&quot;"; break;
        case '\'': entity="&apos;"; break;
        case '\t': entity="&#9;"; break;
        case '\n': entity="&#10;"; break;
        case '\r': entity="&#13;"; break;
        default:
            if(cp<32 || cp==0xfffe || cp==0xffff) return fail(d,"Character is forbidden in XML 1.0");
            continue;
        }
        if(!putn(b,s+start,first-start) || !puts_b(b,entity)) return false;
        start=at;
    }
    return putn(b,s+start,n-start);
}
static bool value_xml(Docx *d,PublishBuffer *b,const char *s) { return escape(d,b,s,strlen(s)); }
static const cJSON *field(const cJSON *n,const char *key) { return cJSON_GetObjectItemCaseSensitive(n,key); }
static const char *string(const cJSON *n,const char *key) {
    const cJSON *v=field(n,key);
    return cJSON_IsString(v)?v->valuestring:"";
}
static bool is(const cJSON *n,const char *type) { return !strcmp(string(n,"type"),type); }
static bool hidden(const cJSON *n) {
    const cJSON *m;
    cJSON_ArrayForEach(m,field(n,"marks")) if(is(m,"notelabComment")) return true;
    return false;
}
static bool integer_in(const cJSON *n,int min,int max) {
    return cJSON_IsNumber(n) && n->valueint>=min && n->valueint<=max && n->valuedouble==n->valueint;
}
/* OPC relationship targets are URI references. Keep existing escapes, and
 * percent-encode spaces and non-URI bytes before escaping the XML attribute. */
static bool uri_xml(Docx *d,PublishBuffer *b,const char *s) {
    size_t n=strlen(s),start=0;
    if(ce_csl_unicode_validate(s,n,NULL)!=CE_CSL_UNICODE_OK) return fail(d,"Invalid UTF-8 hyperlink");
    for(size_t i=0;i<n;i++) {
        unsigned char c=(unsigned char)s[i];
        if((c>='A' && c<='Z') || (c>='a' && c<='z') || (c>='0' && c<='9') ||
           strchr("-._~:/?#[]@!$&'()*+,;=",c) ||
           (c=='%' && n-i>=3 && ce_hex_digit((unsigned char)s[i+1])>=0 && ce_hex_digit((unsigned char)s[i+2])>=0)) continue;
        if(!escape(d,b,s+start,i-start) || !putf(b,"%%%02X",(unsigned)c)) return false;
        start=i+1;
    }
    return escape(d,b,s+start,n-start);
}
static size_t relationship(Docx *d,const char *kind,const char *target,bool external) {
    PublishBuffer *b=&d->xml[DOC_RELS];
    size_t id=++d->relationships;
    if(!putf(b,"<Relationship Id=\"rId%zu\" Type=\"" R_NS "/%s\" Target=\"",id,kind) ||
       !(external?uri_xml(d,b,target):value_xml(d,b,target)) ||
       !puts_b(b,external?"\" TargetMode=\"External\"/>":"\"/>")) return 0;
    return id;
}
static bool styles(Docx *d) {
    PublishBuffer *b=&d->xml[STYLES];
    puts_b(b,XML_HEAD "<w:styles xmlns:w=\"" W_NS "\">"
        "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\"><w:name w:val=\"Normal\"/>"
        "<w:qFormat/><w:pPr><w:spacing w:after=\"120\"/></w:pPr><w:rPr><w:sz w:val=\"22\"/></w:rPr></w:style>");
    const unsigned sizes[]={36,30,26,24,22,22};
    for(unsigned i=0;i<6;i++) {
        putf(b,"<w:style w:type=\"paragraph\" w:styleId=\"Heading%u\"><w:name w:val=\"heading %u\"/>"
               "<w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:qFormat/><w:pPr>"
               "<w:keepNext/><w:keepLines/><w:spacing w:before=\"240\" w:after=\"100\"/>"
               "<w:outlineLvl w:val=\"%u\"/></w:pPr><w:rPr><w:b/><w:sz w:val=\"%u\"/></w:rPr></w:style>",
             i+1,i+1,i,sizes[i]);
    }
    return puts_b(b,
        "<w:style w:type=\"paragraph\" w:styleId=\"Quote\"><w:name w:val=\"Quote\"/>"
        "<w:basedOn w:val=\"Normal\"/><w:pPr><w:ind w:left=\"720\"/></w:pPr><w:rPr><w:i/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"CodeBlock\"><w:name w:val=\"Code Block\"/>"
        "<w:basedOn w:val=\"Normal\"/><w:pPr><w:spacing w:after=\"0\"/></w:pPr>"
        "<w:rPr><w:rFonts w:ascii=\"Courier New\" w:hAnsi=\"Courier New\"/><w:sz w:val=\"20\"/></w:rPr></w:style>"
        "<w:style w:type=\"character\" w:styleId=\"InlineCode\"><w:name w:val=\"Inline Code\"/>"
        "<w:rPr><w:rFonts w:ascii=\"Courier New\" w:hAnsi=\"Courier New\"/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"FootnoteText\"><w:name w:val=\"footnote text\"/>"
        "<w:basedOn w:val=\"Normal\"/><w:pPr><w:spacing w:after=\"0\"/></w:pPr><w:rPr><w:sz w:val=\"20\"/>"
        "</w:rPr></w:style></w:styles>");
}
static bool start_numbering(Docx *d) {
    PublishBuffer *b=&d->xml[NUMBERING];
    puts_b(b,XML_HEAD "<w:numbering xmlns:w=\"" W_NS "\">");
    for(unsigned ordered=0;ordered<=1;ordered++) {
        putf(b,"<w:abstractNum w:abstractNumId=\"%u\"><w:multiLevelType w:val=\"multilevel\"/>",ordered);
        for(unsigned i=0;i<8;i++) {
            putf(b,"<w:lvl w:ilvl=\"%u\"><w:start w:val=\"1\"/><w:numFmt w:val=\"%s\"/>"
                   "<w:lvlText w:val=\"",i,ordered?"decimal":"bullet");
            if(ordered) putf(b,"%%%u.",i+1);
            else puts_b(b,"•");
            putf(b,"\"/><w:lvlJc w:val=\"left\"/><w:pPr><w:tabs><w:tab w:val=\"num\" w:pos=\"%u\"/>"
                   "</w:tabs><w:ind w:left=\"%u\" w:hanging=\"360\"/></w:pPr></w:lvl>",720*(i+1),720*(i+1));
        }
        puts_b(b,"</w:abstractNum>");
    }
    return !b->failed;
}
static bool start_package(Docx *d,const char *title,const char *author) {
    d->remaining=CE_BUNDLE_MAX_BYTES-22; /* End of central directory. */
    for(size_t i=0;i<PART_COUNT;i++) {
        d->xml[i].limit=CE_BUNDLE_MAX_BYTES;
        d->xml[i].remaining=&d->remaining;
    }
    PublishBuffer *types=&d->xml[TYPES],*core=&d->xml[CORE];
    puts_b(types,XML_HEAD "<Types xmlns=\"" PKG_NS "/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Default Extension=\"png\" ContentType=\"image/png\"/><Default Extension=\"jpg\" ContentType=\"image/jpeg\"/>"
        "<Default Extension=\"bmp\" ContentType=\"image/bmp\"/>"
        "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/>"
        "<Override PartName=\"/word/document.xml\" ContentType=\"" WORD_MIME "document.main+xml\"/>"
        "<Override PartName=\"/word/styles.xml\" ContentType=\"" WORD_MIME "styles+xml\"/>"
        "<Override PartName=\"/word/numbering.xml\" ContentType=\"" WORD_MIME "numbering+xml\"/>");
    puts_b(&d->xml[ROOT_RELS],XML_HEAD "<Relationships xmlns=\"" PKG_NS "/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"" R_NS "/officeDocument\" Target=\"word/document.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"" PKG_NS "/relationships/metadata/core-properties\" Target=\"docProps/core.xml\"/>"
        "</Relationships>");
    puts_b(core,XML_HEAD "<cp:coreProperties xmlns:cp=\"" PKG_NS "/metadata/core-properties\" "
        "xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>");
    if(!value_xml(d,core,title) || !puts_b(core,"</dc:title><dc:creator>") ||
       !value_xml(d,core,author) || !puts_b(core,"</dc:creator></cp:coreProperties>")) return false;
    puts_b(&d->xml[DOCUMENT],XML_HEAD "<w:document xmlns:w=\"" W_NS "\" xmlns:r=\"" R_NS "\" "
        "xmlns:wp=\"" DRAW_NS "/wordprocessingDrawing\" xmlns:a=\"" DRAW_NS "/main\" "
        "xmlns:pic=\"" DRAW_NS "/picture\"><w:body>");
    puts_b(&d->xml[DOC_RELS],XML_HEAD "<Relationships xmlns=\"" PKG_NS "/relationships\">");
    return !types->failed && !d->xml[ROOT_RELS].failed && !d->xml[DOCUMENT].failed &&
           relationship(d,"styles","styles.xml",false) && relationship(d,"numbering","numbering.xml",false) &&
           styles(d) && start_numbering(d);
}

/* Native Word highlights use a fixed palette. Other background colors use
 * run shading, which can represent each RGB channel exactly. */
static const struct { const char *css,*rgb,*highlight; } colors[]={
    {"black","000000","black"},{"white","FFFFFF","white"},{"red","FF0000","red"},
    {"lime","00FF00","green"},{"blue","0000FF","blue"},{"yellow","FFFF00","yellow"},
    {"cyan","00FFFF","cyan"},{"aqua","00FFFF","cyan"},{"magenta","FF00FF","magenta"},
    {"fuchsia","FF00FF","magenta"},{"navy","000080","darkBlue"},{"teal","008080","darkCyan"},
    {"green","008000","darkGreen"},{"purple","800080","darkMagenta"},{"maroon","800000","darkRed"},
    {"olive","808000","darkYellow"},{"gray","808080","darkGray"},{"grey","808080","darkGray"},
    {"silver","C0C0C0","lightGray"},{"orange","FFA500",NULL}
};
static bool rgb_color(const char *s,char rgb[7]) {
    unsigned char channels[4];
    if(ce_css_color_channels(s,channels)) {
        /* Word run colors are opaque. Composite RGBA on the default white page. */
        unsigned opaque[3],alpha=channels[3];
        for(size_t i=0;i<3;i++) opaque[i]=(channels[i]*alpha+255*(255-alpha)+127)/255;
        snprintf(rgb,7,"%02X%02X%02X",opaque[0],opaque[1],opaque[2]);
        return true;
    }
    char name[16]; size_t n=strlen(s);
    if(n>=sizeof name) return false;
    for(size_t i=0;i<=n;i++) name[i]=(s[i]>='A' && s[i]<='Z')?(char)(s[i]+32):s[i];
    if(!strcmp(name,"transparent")) { memcpy(rgb,"FFFFFF",7); return true; }
    for(size_t i=0;i<sizeof colors/sizeof *colors;i++)
        if(!strcmp(name,colors[i].css)) { memcpy(rgb,colors[i].rgb,7); return true; }
    return false;
}
static bool run_properties(Docx *d,PublishBuffer *b,const CeStyle *s) {
    unsigned marks=s->marks & ~(unsigned)CE_MARK_FOOTNOTE;
    if(!marks) return true;
    char rgb[7];
    puts_b(b,"<w:rPr>");
    if(marks&CE_MARK_CODE) puts_b(b,"<w:rStyle w:val=\"InlineCode\"/>");
    if(marks&CE_MARK_BOLD) puts_b(b,"<w:b/>");
    if(marks&CE_MARK_ITALIC) puts_b(b,"<w:i/>");
    if(marks&CE_MARK_STRIKE) puts_b(b,"<w:strike/>");
    if(marks&CE_MARK_COLOR) {
        if(!rgb_color(s->color,rgb)) return fail(d,"Unsupported DOCX text color");
        putf(b,"<w:color w:val=\"%s\"/>",rgb);
    } else if(marks&CE_MARK_LINK) puts_b(b,"<w:color w:val=\"0563C1\"/>");
    const char *highlight=NULL;
    if(marks&CE_MARK_HIGHLIGHT) {
        if(!rgb_color(*s->highlight?s->highlight:"yellow",rgb)) return fail(d,"Unsupported DOCX highlight color");
        for(size_t i=0;i<sizeof colors/sizeof *colors;i++)
            if(!strcmp(rgb,colors[i].rgb)) { highlight=colors[i].highlight; break; }
        if(highlight) putf(b,"<w:highlight w:val=\"%s\"/>",highlight);
    }
    if(marks&(CE_MARK_UNDERLINE|CE_MARK_LINK)) puts_b(b,"<w:u w:val=\"single\"/>");
    if((marks&CE_MARK_HIGHLIGHT) && !highlight) putf(b,"<w:shd w:val=\"clear\" w:fill=\"%s\"/>",rgb);
    return puts_b(b,"</w:rPr>");
}
static bool text_run(Docx *d,PublishBuffer *b,const CeStyle *style,const char *s) {
    bool link=style && (style->marks&CE_MARK_LINK);
    if(link) {
        if(!ce_publish_safe_link(style->link)) return fail(d,"Invalid or unsafe DOCX hyperlink");
        if(*style->link=='#') {
            if(!puts_b(b,"<w:hyperlink w:anchor=\"") || !value_xml(d,b,style->link+1) || !puts_b(b,"\">")) return false;
        } else {
            size_t id=relationship(d,"hyperlink",style->link,true);
            if(!id || !putf(b,"<w:hyperlink r:id=\"rId%zu\">",id)) return false;
        }
    }
    if(!puts_b(b,"<w:r>") || (style && !run_properties(d,b,style))) return false;
    while(*s) {
        size_t n=strcspn(s,"\t\r\n");
        if(n && (!puts_b(b,"<w:t xml:space=\"preserve\">") || !escape(d,b,s,n) || !puts_b(b,"</w:t>"))) return false;
        s+=n;
        if(*s) {
            if(!puts_b(b,*s=='\t'?"<w:tab/>":"<w:br/>")) return false;
            if(*s=='\r' && s[1]=='\n') ++s;
            ++s;
        }
    }
    return puts_b(b,link?"</w:r></w:hyperlink>":"</w:r>");
}

typedef struct ListItem { size_t id; unsigned level; bool first; struct ListItem *parent; const char *checkbox; } ListItem;
typedef struct { ListItem *item; const char *align; bool quoted; } Layout;

/* Every rendered leaf opens a paragraph here. Only its first paragraph
 * consumes a list item's number. Continuations align with the item's text. */
static bool paragraph(Docx *d,Layout layout,const char *style,bool rule) {
    PublishBuffer *b=&d->xml[DOCUMENT];
    ListItem *item=layout.item;
    if(item && item->parent && item->parent->first) {
        Layout parent=layout; parent.item=item->parent;
        if(!paragraph(d,parent,NULL,false) || !puts_b(b,"</w:p>")) return false;
    }
    if(!style && layout.quoted) style="Quote";
    puts_b(b,"<w:p>");
    if(!style && !item && !layout.align && !rule) return !b->failed;
    puts_b(b,"<w:pPr>");
    if(style) putf(b,"<w:pStyle w:val=\"%s\"/>",style);
    if(item && item->first && !item->checkbox)
        putf(b,"<w:numPr><w:ilvl w:val=\"%u\"/><w:numId w:val=\"%zu\"/></w:numPr>",item->level,item->id);
    if(rule) puts_b(b,"<w:pBdr><w:bottom w:val=\"single\" w:sz=\"6\" w:space=\"1\" w:color=\"auto\"/></w:pBdr>");
    if(item && item->first && item->checkbox)
        putf(b,"<w:ind w:left=\"%u\" w:hanging=\"360\"/>",720*(item->level+1));
    else if(item && !item->first) putf(b,"<w:ind w:left=\"%u\"/>",720*(item->level+1));
    if(layout.align) putf(b,"<w:jc w:val=\"%s\"/>",layout.align);
    if(!puts_b(b,"</w:pPr>")) return false;
    if(item && item->first) {
        item->first=false;
        if(item->checkbox) return text_run(d,b,NULL,item->checkbox);
    }
    return true;
}
static bool footnote(Docx *d,const char *note) {
    PublishBuffer *b=&d->xml[FOOTNOTES];
    if(!d->footnotes) {
        if(!relationship(d,"footnotes","footnotes.xml",false) ||
           !puts_b(&d->xml[TYPES],"<Override PartName=\"/word/footnotes.xml\" ContentType=\"" WORD_MIME "footnotes+xml\"/>") ||
           !puts_b(b,XML_HEAD "<w:footnotes xmlns:w=\"" W_NS "\">")) return false;
    }
    size_t id=++d->footnotes;
    return putf(&d->xml[DOCUMENT],"<w:r><w:rPr><w:vertAlign w:val=\"superscript\"/></w:rPr>"
                "<w:footnoteReference w:id=\"%zu\"/></w:r>",id) &&
           putf(b,"<w:footnote w:id=\"%zu\"><w:p><w:pPr><w:pStyle w:val=\"FootnoteText\"/></w:pPr>"
                "<w:r><w:rPr><w:vertAlign w:val=\"superscript\"/></w:rPr><w:footnoteRef/></w:r>"
                "<w:r><w:t xml:space=\"preserve\"> </w:t></w:r>",id) &&
           text_run(d,b,NULL,note) && puts_b(b,"</w:p></w:footnote>");
}

static Media *load_image(Docx *d,const char *uri) {
    const char *asset=ce_image_asset_name(uri);
    if(!asset) { fail(d,"DOCX images must be managed local PNG, JPEG or BMP assets"); return NULL; }
    for(size_t i=0;i<d->media_count;i++)
        if(!strcmp(asset,d->media[i].asset)) return &d->media[i];
    if(d->media_count>=CE_BUNDLE_MAX_ENTRIES-(PART_COUNT-1)) { fail(d,"DOCX exceeds 10,000 ZIP entries"); return NULL; }
    if(d->media_count==d->media_capacity) {
        size_t next=d->media_capacity?2*d->media_capacity:8;
        Media *media=realloc(d->media,next*sizeof *media);
        if(!media) return NULL;
        d->media=media; d->media_capacity=next;
    }
    Media *m=&d->media[d->media_count];
    *m=(Media){.asset=asset};
    if(!ce_image_publish_read(d->images,uri,&m->bytes,&m->size,&m->info,NULL,d->error,d->capacity)) return NULL;
    ++d->media_count; /* Own the validated bytes, including on all subsequent failures. */
    snprintf(m->path,sizeof m->path,"word/media/image%zu.%s",d->media_count,m->info.extension);
    size_t headers=76+2*strlen(m->path);
    if(headers>d->remaining || m->size>d->remaining-headers) { fail(d,"DOCX exceeds 128 MiB"); return NULL; }
    d->remaining-=headers+m->size;
    m->relationship=relationship(d,"image",m->path+5,false);
    return m->relationship?m:NULL;
}
static bool drawing(Docx *d,const cJSON *attrs) {
    const cJSON *width=field(attrs,"width"),*alt=field(attrs,"alt"),*caption=field(attrs,"caption");
    if((width && !integer_in(width,0,2400)) || (alt && !cJSON_IsString(alt)) || (caption && !cJSON_IsString(caption)))
        return fail(d,"Invalid DOCX image width, alternative text or caption");
    Media *m=load_image(d,string(attrs,"src"));
    if(!m) return false;
    unsigned px=width && width->valueint?(unsigned)width->valueint:m->info.width;
    unsigned long long cx=(unsigned long long)px*9525; /* CSS pixel = 1/96 inch. */
    unsigned long long cy=(cx*m->info.height+m->info.width/2)/m->info.width;
    if(!cy) cy=1;
    size_t id=++d->drawings;
    PublishBuffer *b=&d->xml[DOCUMENT];
    return putf(b,"<w:r><w:drawing><wp:inline><wp:extent cx=\"%llu\" cy=\"%llu\"/>"
                "<wp:docPr id=\"%zu\" name=\"Picture %zu\" descr=\"",cx,cy,id,id) &&
           value_xml(d,b,string(attrs,"alt")) &&
           puts_b(b,"\"/><wp:cNvGraphicFramePr><a:graphicFrameLocks noChangeAspect=\"1\"/></wp:cNvGraphicFramePr>"
                "<a:graphic><a:graphicData uri=\"" DRAW_NS "/picture\"><pic:pic><pic:nvPicPr>") &&
           putf(b,"<pic:cNvPr id=\"%zu\" name=\"%s\"/><pic:cNvPicPr/></pic:nvPicPr>"
                "<pic:blipFill><a:blip r:embed=\"rId%zu\"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>"
                "<pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"%llu\" cy=\"%llu\"/></a:xfrm>"
                "<a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr></pic:pic>"
                "</a:graphicData></a:graphic></wp:inline></w:drawing></w:r>",id,m->path+11,m->relationship,cx,cy);
}

/* The CSL callback returns an HTML fragment. Its ordinary text nodes have
 * already been entity-decoded by Note Lab's fragment parser. Keep table rows
 * and block boundaries, including the space between label and body cells. */
static bool flush_html(Docx *d,PublishBuffer *line,Layout layout) {
    if(line->failed) return false;
    if(line->size && line->data[strspn(line->data," \t\r\n")]) {
        if(!paragraph(d,layout,NULL,false) || !text_run(d,&d->xml[DOCUMENT],NULL,line->data) ||
           !puts_b(&d->xml[DOCUMENT],"</w:p>")) return false;
    }
    line->size=0;
    if(line->data) line->data[0]=0;
    return true;
}
static bool html_content(Docx *d,const cJSON *node,PublishBuffer *line,Layout layout) {
    const char *tag=string(node,"type");
    if(!strcmp(tag,"#text")) {
        const char *s=string(node,"text");
        if(!line->size && !s[strspn(s," \r\n\t")]) return true;
        return puts_b(line,s);
    }
    if(!strcmp(tag,"br")) return puts_b(line,"\n");
    if(!strcmp(tag,"script") || !strcmp(tag,"style") || field(field(node,"attrs"),"data-notelab-comment")) return true;
    bool block=!strcmp(tag,"div") || !strcmp(tag,"p") || !strcmp(tag,"tr") || !strcmp(tag,"section") ||
               !strcmp(tag,"li") || !strcmp(tag,"blockquote") || !strcmp(tag,"table");
    if(block && !flush_html(d,line,layout)) return false;
    if(!strcmp(tag,"blockquote")) layout.quoted=true;
    if((!strcmp(tag,"td") || !strcmp(tag,"th")) && line->size && !puts_b(line,"\t")) return false;
    const cJSON *child;
    cJSON_ArrayForEach(child,field(node,"content"))
        if(!html_content(d,child,line,layout)) return false;
    return !block || flush_html(d,line,layout);
}
static bool citation(Docx *d,const cJSON *node,Layout layout) {
    if(!d->atom) return fail(d,"DOCX citation or bibliography requires a fresh citation resolver");
    char *html=d->atom(d->context,node,d->error,d->capacity);
    if(!html) {
        if(d->error && d->capacity && !*d->error) fail(d,"Cannot resolve DOCX citation or bibliography");
        return false;
    }
    size_t n=strlen(html);
    cJSON *root=NULL;
    if(n>LIMIT || ce_csl_unicode_validate(html,n,NULL)!=CE_CSL_UNICODE_OK)
        fail(d,"Citation HTML exceeds 16 MiB or contains invalid UTF-8");
    else root=ce_document_parse_html_fragment(html,d->error,d->capacity);
    free(html);
    PublishBuffer line={0};
    bool ok=root && html_content(d,root,&line,layout) && flush_html(d,&line,layout);
    free(line.data); cJSON_Delete(root);
    return ok;
}

static bool inline_paragraph(Docx *d,const cJSON *node,Layout layout,const char *style) {
    const cJSON *content=field(node,"content"),*child=content?content->child:NULL;
    /* An intentionally empty paragraph survives. A paragraph containing only
     * private comments disappears without consuming a number or footnote ID. */
    if(child) {
        while(child && hidden(child)) child=child->next;
        if(!child) return true;
    }
    if(!paragraph(d,layout,style,false)) return false;
    const char *pending="";
    for(;child;child=child->next) {
        bool supported;
        CeStyle marks=ce_document_node_style(child,&supported);
        if(marks.marks&CE_MARK_COMMENT) continue;
        if(!supported) return fail(d,"Unsupported DOCX inline mark");
        if(*pending && strcmp(pending,marks.footnote) && !footnote(d,pending)) return false;
        pending=marks.footnote;
        if(is(child,"text")) {
            if(!text_run(d,&d->xml[DOCUMENT],&marks,string(child,"text"))) return false;
        } else if(is(child,"hardBreak")) {
            if(!text_run(d,&d->xml[DOCUMENT],&marks,"\n")) return false;
        } else if(is(child,"image")) {
            if(!drawing(d,field(child,"attrs"))) return false;
        } else return fail(d,"Unsupported inline node in DOCX paragraph");
    }
    return (!*pending || footnote(d,pending)) && puts_b(&d->xml[DOCUMENT],"</w:p>");
}
static bool block_node(Docx *,const cJSON *,Layout,unsigned);
static bool blocks(Docx *d,const cJSON *parent,Layout layout,unsigned depth) {
    const cJSON *child;
    cJSON_ArrayForEach(child,field(parent,"content"))
        if(!block_node(d,child,layout,depth+1)) return false;
    return true;
}
static bool list(Docx *d,const cJSON *node,Layout layout,unsigned depth) {
    bool ordered=is(node,"orderedList"), task=is(node,"taskList");
    unsigned level=layout.item?layout.item->level+1:0;
    if(level>=8) return fail(d,"DOCX lists support eight nesting levels");
    const cJSON *start=field(field(node,"attrs"),"start");
    if(ordered && start && !integer_in(start,0,999999999)) return fail(d,"Invalid DOCX ordered-list start");
    ListItem *parent=layout.item;
    size_t id=task?0:++d->lists;
    if(!task && !putf(&d->xml[NUMBERING],"<w:num w:numId=\"%zu\"><w:abstractNumId w:val=\"%u\"/>"
             "<w:lvlOverride w:ilvl=\"%u\"><w:startOverride w:val=\"%d\"/></w:lvlOverride></w:num>",
             id,ordered?1u:0u,level,ordered && start?start->valueint:1)) return false;
    const cJSON *child;
    cJSON_ArrayForEach(child,field(node,"content")) {
        if(hidden(child)) continue;
        if(!is(child,task?"taskItem":"listItem")) return fail(d,"Expected a DOCX list item");
        ListItem item={id,level,true,parent,NULL};
        if(task) item.checkbox=cJSON_IsTrue(field(field(child,"attrs"),"checked"))?"☑ ":"☐ ";
        layout.item=&item;
        if(!blocks(d,child,layout,depth+1)) return false;
    }
    return true;
}
static bool word_table(Docx *d,const cJSON *node,Layout layout,unsigned depth) {
    PublishBuffer *b=&d->xml[DOCUMENT];
    const cJSON *rows=field(node,"content"),*row,*cell;
    int cols=cJSON_GetArraySize(field(rows->child,"content"));
    int width=9360/cols; /* US Letter text area, in twips. */
    puts_b(b,"<w:tbl><w:tblPr><w:tblW w:w=\"5000\" w:type=\"pct\"/><w:tblBorders>");
    static const char *const edges[]={"top","left","bottom","right","insideH","insideV"};
    for (size_t i=0;i<sizeof edges/sizeof *edges;++i)
        putf(b,"<w:%s w:val=\"single\" w:sz=\"4\" w:color=\"auto\"/>",edges[i]);
    puts_b(b,"</w:tblBorders></w:tblPr><w:tblGrid>");
    for (int i=0;i<cols;++i) putf(b,"<w:gridCol w:w=\"%d\"/>",width);
    puts_b(b,"</w:tblGrid>");
    bool repeating=true;
    cJSON_ArrayForEach(row,rows) {
        puts_b(b,"<w:tr>");
        repeating=repeating && ce_table_header_row(row);
        if (repeating) puts_b(b,"<w:trPr><w:tblHeader/></w:trPr>");
        cJSON_ArrayForEach(cell,field(row,"content")) {
            putf(b,"<w:tc><w:tcPr><w:tcW w:w=\"%d\" w:type=\"dxa\"/>",width);
            if (is(cell,"tableHeader")) puts_b(b,"<w:shd w:val=\"clear\" w:fill=\"E8EDF2\"/>");
            puts_b(b,"</w:tcPr>");
            size_t start=b->size;
            Layout inner=layout;
            inner.item=NULL;
            const char *alignment=string(field(cell,"attrs"),"textAlign");
            if (*alignment) inner.align=alignment;
            if (!hidden(cell) && !hidden(row) && !blocks(d,cell,inner,depth+2)) return false;
            if (b->size==start) puts_b(b,"<w:p/>");
            if (!puts_b(b,"</w:tc>")) return false;
        }
        puts_b(b,"</w:tr>");
    }
    return puts_b(b,"</w:tbl>");
}
static bool block_node(Docx *d,const cJSON *node,Layout layout,unsigned depth) {
    if(depth>64) return fail(d,"DOCX block nesting exceeds 64 levels");
    if(hidden(node)) return true;
    const cJSON *attrs=field(node,"attrs"),*align=field(attrs,"textAlign");
    if(align && !cJSON_IsNull(align)) {
        const char *s=string(attrs,"textAlign");
        if(!cJSON_IsString(align)) return fail(d,"Invalid DOCX paragraph alignment");
        if(!strcmp(s,"justify") || !strcmp(s,"both")) layout.align="both";
        else if(!strcmp(s,"left") || !strcmp(s,"center") || !strcmp(s,"right")) layout.align=s;
        else if(*s) return fail(d,"Unsupported DOCX paragraph alignment");
    }
    if(is(node,"paragraph")) return inline_paragraph(d,node,layout,NULL);
    if(is(node,"table")) return word_table(d,node,layout,depth);
    if(is(node,"heading")) {
        const cJSON *level=field(attrs,"level");
        if(!integer_in(level,1,6)) return fail(d,"Invalid DOCX heading level");
        char style[]="Heading1";
        style[7]=(char)('0'+level->valueint);
        return inline_paragraph(d,node,layout,style);
    }
    if(is(node,"blockquote")) { layout.quoted=true; return blocks(d,node,layout,depth); }
    if(is(node,"codeBlock")) return inline_paragraph(d,node,layout,"CodeBlock");
    if(is(node,"orderedList") || is(node,"bulletList") || is(node,"taskList")) return list(d,node,layout,depth);
    if(is(node,"horizontalRule")) return paragraph(d,layout,NULL,true) && puts_b(&d->xml[DOCUMENT],"</w:p>");
    if(is(node,"pageBreak")) return puts_b(&d->xml[DOCUMENT],PAGE_BREAK);
    if(is(node,"image")) {
        if(!paragraph(d,layout,NULL,false) || !drawing(d,attrs) || !puts_b(&d->xml[DOCUMENT],"</w:p>")) return false;
        const char *caption=string(attrs,"caption");
        return !*caption || (paragraph(d,layout,NULL,false) && text_run(d,&d->xml[DOCUMENT],NULL,caption) &&
                             puts_b(&d->xml[DOCUMENT],"</w:p>"));
    }
    if(is(node,"zoteroCitationBlock") || is(node,"zoteroEndnoteSection")) return citation(d,node,layout);
    return fail(d,"Unsupported DOCX document block");
}
static bool finish_package(Docx *d,unsigned char **out,size_t *size) {
    puts_b(&d->xml[DOCUMENT],"<w:sectPr><w:pgSz w:w=\"12240\" w:h=\"15840\"/>"
           "<w:pgMar w:top=\"1440\" w:right=\"1440\" w:bottom=\"1440\" w:left=\"1440\" "
           "w:header=\"720\" w:footer=\"720\" w:gutter=\"0\"/></w:sectPr></w:body></w:document>");
    puts_b(&d->xml[DOC_RELS],"</Relationships>"); puts_b(&d->xml[NUMBERING],"</w:numbering>");
    puts_b(&d->xml[TYPES],"</Types>");
    if(d->footnotes) puts_b(&d->xml[FOOTNOTES],"</w:footnotes>");
    size_t parts=d->footnotes?PART_COUNT:PART_COUNT-1;
    for(size_t i=0;i<parts;i++) {
        size_t headers=76+2*strlen(paths[i]);
        if(d->xml[i].failed || headers>d->remaining) return fail(d,"DOCX exceeds 128 MiB or memory is exhausted");
        d->remaining-=headers;
    }
    size_t count=parts+d->media_count;
    if(count>CE_BUNDLE_MAX_ENTRIES) return fail(d,"DOCX exceeds 10,000 ZIP entries");
    CeBundleEntry *entries=calloc(count,sizeof *entries);
    if(!entries) return false;
    for(size_t i=0;i<parts;i++)
        entries[i]=(CeBundleEntry){paths[i],(const unsigned char *)d->xml[i].data,d->xml[i].size};
    for(size_t i=0;i<d->media_count;i++) {
        const Media *m=&d->media[i];
        entries[parts+i]=(CeBundleEntry){m->path,m->bytes,m->size};
    }
    bool ok=ce_bundle_write(entries,count,out,size,d->error,d->capacity);
    free(entries);
    return ok;
}
bool ce_publish_docx(const CeDocxSection *sections,size_t count,const CeDocxOptions *options,
                     CePublishAtomHtml atom,void *context,CeImageStore *images,
                     unsigned char **out,size_t *size,char *error,size_t capacity) {
    Docx d={.atom=atom,.context=context,.images=images,.error=error,.capacity=capacity};
    if(error && capacity) *error=0;
    if(!out || !size || !sections || !count || count>CE_BUNDLE_MAX_ENTRIES)
        return fail(&d,"DOCX requires valid outputs and between 1 and 10,000 sections");
    const char *title=options?options->title:NULL;
    if((!title || !*title) && count==1) title=sections[0].title;
    bool ok=start_package(&d,title && *title?title:"Note Lab",options && options->author?options->author:"");
    PublishBuffer *body=&d.xml[DOCUMENT];
    for(size_t i=0;ok && i<count;i++) {
        const cJSON *root=ce_document_root(sections[i].doc);
        if(!is(root,"doc")) { ok=fail(&d,"Missing DOCX section document"); break; }
        if(i) ok=puts_b(body,PAGE_BREAK);
        if(ok && count>1 && sections[i].title && *sections[i].title)
            ok=paragraph(&d,(Layout){0},"Heading1",false) && text_run(&d,body,NULL,sections[i].title) && puts_b(body,"</w:p>");
        if(ok && !hidden(root)) ok=blocks(&d,root,(Layout){0},0);
    }
    if(ok) ok=finish_package(&d,out,size);
    if(!ok && error && capacity && !*error) fail(&d,"DOCX exceeds 128 MiB or memory is exhausted");
    for(size_t i=0;i<PART_COUNT;i++) free(d.xml[i].data);
    for(size_t i=0;i<d.media_count;i++) free(d.media[i].bytes);
    free(d.media);
    return ok;
}
