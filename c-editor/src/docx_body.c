#include "docx_parts.h"
#include <expat.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>

typedef enum {
    ROOT,QUOTE,OL,UL,LI,P,H1,H2,H3,H4,H5,H6,PRE,CODE,HR,FIGURE,IMG,CAPTION,
    STRONG,EM,U,SPAN,MARK,A,BR,CITATION,BIB,UNKNOWN
} Element;

typedef struct {
    bool bold,italic,underline,link,yellow;
    char color[7],fill[7];
} RunFormat;
typedef struct {
    Element element;
    const char *align;
    RunFormat run;
    size_t number,bookmark;
    unsigned list_level,quotes;
    bool pending,has_child,tagged_code;
} Frame;
typedef struct {
    DocxParts *parts;
    XML_Parser parser;
    Frame stack[96];
    size_t depth,headings,lists,last_anchor;
    bool abstracts[2],failed;
    PublishBuffer text;
} Reader;

static bool put_format(PublishBuffer *out,const char *format,...) {
    char text[512]; va_list args;
    va_start(args,format);
    int count=vsnprintf(text,sizeof text,format,args);
    va_end(args);
    if(count<0 || (size_t)count>=sizeof text) { out->failed=true; return false; }
    return putn(out,text,(size_t)count);
}
static bool reject(Reader *r,const char *message) {
    if(!r->failed) {
        r->failed=true;
        if(message || !r->parts->error || !r->parts->capacity || !*r->parts->error)
            docx_fail(r->parts,message?message:"Word 正文输出超过限制或内存不足");
        XML_StopParser(r->parser,XML_FALSE);
    }
    return false;
}
static Element element(const char *name) {
    static const char *const names[]={"manuscript","blockquote","ol","ul","li","p","h1","h2","h3","h4","h5","h6",
        "pre","code","hr","figure","img","figcaption","strong","em","u","span","mark","a","br","nl-citation","nl-bibliography"};
    for(size_t i=0;i<sizeof names/sizeof *names;i++) if(!strcmp(name,names[i])) return (Element)i;
    return UNKNOWN;
}
static bool heading(Element e) { return e>=H1 && e<=H6; }
static bool inline_parent(Element e) {
    return e==P || heading(e) || e==CAPTION || (e>=STRONG && e<=A);
}
static bool block_parent(Element e) { return e==ROOT || e==QUOTE || e==LI; }
static bool allowed_child(Element parent,Element child) {
    switch(child) {
        case ROOT: case UNKNOWN: return false;
        case LI: return parent==OL || parent==UL;
        case CODE: return parent==PRE;
        case IMG: case CAPTION: return parent==FIGURE;
        case STRONG: case EM: case U: case SPAN: case MARK: case A: case BR: return inline_parent(parent);
        default: return block_parent(parent);
    }
}
static bool style_attr(Element e) {
    return e==SPAN || e==MARK || e==IMG || e==P || heading(e) || e==OL || e==UL || e==LI || e==QUOTE;
}
static bool allowed_attr(Element e,const char *key) {
    if(!strcmp(key,"style")) return style_attr(e);
    if(!strcmp(key,"id")) return heading(e) || e==CITATION;
    if(!strcmp(key,"href")) return e==A;
    if(!strcmp(key,"start")) return e==OL;
    if(!strcmp(key,"class")) return e==CODE;
    if(!strcmp(key,"alt") || !strcmp(key,"src") || !strcmp(key,"width")) return e==IMG;
    return false;
}
static const char *attr(const char **attributes,const char *name) {
    for(size_t i=0;attributes[i];i+=2) if(!strcmp(attributes[i],name)) return attributes[i+1];
    return NULL;
}
static bool decimal(const char *s,unsigned maximum,unsigned *out) {
    if(!s || !*s) return false;
    unsigned n=0;
    for(;*s;s++) {
        if(*s<'0' || *s>'9') return false;
        unsigned digit=(unsigned)(*s-'0');
        if(n>(maximum-digit)/10) return false;
        n=n*10+digit;
    }
    *out=n; return true;
}
static bool section_id(const char *s,unsigned *id) {
    return s && !strncmp(s,"section-",8) && s[8]>='1' && s[8]<='9' && decimal(s+8,999999999,id);
}
static bool color_value(const char *s,char result[7]) {
    static const struct { const char *name,*rgb; } colors[]={
        {"black","000000"},{"silver","C0C0C0"},{"gray","808080"},{"grey","808080"},{"white","FFFFFF"},
        {"maroon","800000"},{"red","FF0000"},{"purple","800080"},{"fuchsia","FF00FF"},{"green","008000"},
        {"lime","00FF00"},{"olive","808000"},{"yellow","FFFF00"},{"navy","000080"},{"blue","0000FF"},
        {"teal","008080"},{"aqua","00FFFF"},{"orange","FFA500"},{"pink","FFC0CB"},{"brown","A52A2A"},
        {"cyan","00FFFF"},{"magenta","FF00FF"},{"rebeccapurple","663399"}
    };
    if(*s!='#') {
        for(size_t i=0;i<sizeof colors/sizeof *colors;i++) {
            const char *a=s,*b=colors[i].name;
            while(*a && *b && tolower((unsigned char)*a)==*b) { a++; b++; }
            if(!*a && !*b) { memcpy(result,colors[i].rgb,7); return true; }
        }
        return false;
    }
    size_t length=strlen(++s);
    if(length!=3 && length!=6 && length!=8) return false;
    if(length==8 && (tolower((unsigned char)s[6])!='f' || tolower((unsigned char)s[7])!='f')) return false;
    for(size_t i=0;i<6;i++) {
        unsigned char digit=(unsigned char)s[length==3?i/2:i];
        if(!isxdigit(digit)) return false;
        result[i]=(char)toupper(digit);
    }
    result[6]=0; return true;
}
static const char *alignment(const char *s) {
    if(!strcmp(s,"text-align:left")) return "left";
    if(!strcmp(s,"text-align:center")) return "center";
    if(!strcmp(s,"text-align:right")) return "right";
    if(!strcmp(s,"text-align:justify")) return "both";
    return NULL;
}
static Frame *item_frame(Reader *r) {
    for(size_t i=r->depth;i>0;i--) if(r->stack[i-1].element==LI) return &r->stack[i-1];
    return NULL;
}
/* Each list has its own numId even if it immediately follows another list.
 * All levels use the local number, just like an XHTML ordered list. */
static bool new_list(Reader *r,Frame *f,unsigned start) {
    if(++f->list_level>9) return reject(r,"Word 原生列表最多支持九层");
    bool ordered=f->element==OL;
    unsigned abstract=ordered?1:0;
    if(!r->abstracts[abstract]) {
        PublishBuffer *b=&r->parts->abstract_nums;
        put_format(b,"<w:abstractNum w:abstractNumId=\"%u\"><w:multiLevelType w:val=\"multilevel\"/>",abstract);
        for(unsigned level=0;level<9;level++) {
            unsigned tab=720*(level+1);
            put_format(b,"<w:lvl w:ilvl=\"%u\"><w:start w:val=\"1\"/><w:numFmt w:val=\"%s\"/>",level,ordered?"decimal":"bullet");
            if(ordered) put_format(b,"<w:lvlText w:val=\"%%%u.\"/>",level+1);
            else puts_b(b,"<w:lvlText w:val=\"•\"/>");
            put_format(b,"<w:lvlJc w:val=\"left\"/><w:pPr><w:tabs><w:tab w:val=\"num\" w:pos=\"%u\"/></w:tabs>"
                "<w:ind w:left=\"%u\" w:hanging=\"360\"/></w:pPr></w:lvl>",tab,tab);
        }
        if(!puts_b(b,"</w:abstractNum>")) return false;
        r->abstracts[abstract]=true;
    }
    f->number=++r->lists;
    return put_format(&r->parts->nums,"<w:num w:numId=\"%zu\"><w:abstractNumId w:val=\"%u\"/>"
        "<w:lvlOverride w:ilvl=\"%u\"><w:startOverride w:val=\"%u\"/></w:lvlOverride></w:num>",
        f->number,abstract,f->list_level-1,start);
}
static bool open_paragraph(Reader *r,Frame *f,const char *style,bool rule) {
    PublishBuffer *b=&r->parts->body;
    Frame *li=item_frame(r);
    bool numbered=li && li->pending;
    puts_b(b,"<w:p>");
    if(!style && f->quotes) style="Quote";
    if(style || li || rule || f->quotes || f->align) {
        puts_b(b,"<w:pPr>");
        if(style) put_format(b,"<w:pStyle w:val=\"%s\"/>",style);
        if(numbered) {
            put_format(b,"<w:numPr><w:ilvl w:val=\"%u\"/><w:numId w:val=\"%zu\"/></w:numPr>",
                li->list_level-1,li->number);
            li->pending=false;
        }
        if(rule) puts_b(b,"<w:pBdr><w:bottom w:val=\"single\" w:sz=\"6\" w:space=\"1\" w:color=\"9CA3AF\"/></w:pBdr>");
        unsigned left=f->quotes*360+(li?li->list_level*720:0);
        if(left) put_format(b,"<w:ind w:left=\"%u\"%s/>",left,numbered?" w:hanging=\"360\"":"");
        if(f->align) put_format(b,"<w:jc w:val=\"%s\"/>",f->align);
        puts_b(b,"</w:pPr>");
    }
    return !b->failed;
}
static bool open_run(Reader *r,const RunFormat *f) {
    PublishBuffer *b=&r->parts->body;
    puts_b(b,"<w:r>");
    if(f->bold || f->italic || f->underline || f->link || f->yellow || *f->color || *f->fill) {
        puts_b(b,"<w:rPr>");
        if(f->link) puts_b(b,"<w:rStyle w:val=\"Hyperlink\"/>");
        if(f->bold) puts_b(b,"<w:b/>");
        if(f->italic) puts_b(b,"<w:i/>");
        if(*f->color) put_format(b,"<w:color w:val=\"%s\"/>",f->color);
        if(f->yellow) puts_b(b,"<w:highlight w:val=\"yellow\"/>");
        if(f->underline) puts_b(b,"<w:u w:val=\"single\"/>");
        if(*f->fill) put_format(b,"<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"%s\"/>",f->fill);
        puts_b(b,"</w:rPr>");
    }
    return !b->failed;
}
static bool open_link(Reader *r,Frame *f,const char *url) {
    if(!url || !*url || f->run.link) return reject(r,"Word 链接无效或发生嵌套");
    f->run.link=true;
    if(*url=='#') {
        unsigned id;
        if(!section_id(url+1,&id)) return reject(r,"Word 链接找不到章节书签");
        if(id>r->last_anchor) r->last_anchor=id;
        return put_format(&r->parts->body,"<w:hyperlink w:anchor=\"Section%u\">",id);
    }
    size_t id;
    return docx_external_link(r->parts,url,&id) &&
        put_format(&r->parts->body,"<w:hyperlink r:id=\"rIdLink%zu\">",id);
}

static bool start_element(Reader *r,const char *name,const char **a) {
    Element e=element(name);
    Frame *parent=r->depth?&r->stack[r->depth-1]:NULL;
    if(r->depth>=sizeof r->stack/sizeof *r->stack) return reject(r,"Word 正文层级过深");
    if((!parent && e!=ROOT) || (parent && !allowed_child(parent->element,e)))
        return reject(r,"Word 不支持此正文元素或嵌套方式");
    for(size_t i=0;a[i];i+=2) if(!allowed_attr(e,a[i]))
        return reject(r,"Word 不支持此正文属性");
    Frame *f=&r->stack[r->depth++];
    *f=(Frame){.element=e};
    if(parent) {
        f->run=parent->run; f->align=parent->align;
        f->number=parent->number; f->list_level=parent->list_level; f->quotes=parent->quotes;
    }
    const char *style=attr(a,"style");
    if(style && e!=IMG && e!=SPAN && e!=MARK && !(f->align=alignment(style)))
        return reject(r,"Word 不支持此段落对齐");
    PublishBuffer *b=&r->parts->body;
    if(heading(e)) {
        unsigned id;
        if(!section_id(attr(a,"id"),&id) || id!=r->headings+1) return reject(r,"Word 标题缺少有效顺序书签");
        f->bookmark=++r->headings;
        char hstyle[]="Heading1"; hstyle[7]=(char)('1'+e-H1);
        return open_paragraph(r,f,hstyle,false) &&
            put_format(b,"<w:bookmarkStart w:id=\"%u\" w:name=\"Section%u\"/>",id,id);
    }
    switch(e) {
        case ROOT: return true;
        case QUOTE: f->quotes++; return true;
        case LI: f->pending=true; return true;
        case OL: case UL: {
            Frame *li=item_frame(r);
            if(li && li->pending && (!open_paragraph(r,parent,NULL,false) || !puts_b(b,"</w:p>"))) return false;
            const char *value=attr(a,"start"); unsigned start=1;
            if(value && !decimal(value,999999999,&start)) return reject(r,"Word 列表起始数字无效");
            return new_list(r,f,start);
        }
        case P: return open_paragraph(r,f,NULL,false);
        case HR: return open_paragraph(r,f,NULL,true) && puts_b(b,"</w:p>");
        case PRE: return open_paragraph(r,f,"Code",false);
        case CODE: {
            if(parent->has_child) return reject(r,"Word 代码块含有多个代码来源");
            parent->has_child=true;
            const char *language=attr(a,"class");
            if(!language) return true;
            if(strncmp(language,"language-",9) || !language[9] || strlen(language)>255)
                return reject(r,"Word 代码语言标记无效或过长");
            f->tagged_code=true;
            return puts_b(b,"<w:sdt><w:sdtPr><w:tag w:val=\"") && docx_xml(b,language,strlen(language)) &&
                puts_b(b,"\"/></w:sdtPr><w:sdtContent>");
        }
        case FIGURE: return true;
        case IMG: {
            const char *src=attr(a,"src"),*alt=attr(a,"alt"),*size=attr(a,"width"); unsigned width=0;
            if(parent->has_child || !src || !alt || (size && !decimal(size,2400,&width)) ||
               (style && strcmp(style,"max-width:100%;height:auto"))) return reject(r,"Word 图片属性无效");
            parent->has_child=true;
            return open_paragraph(r,f,NULL,false) && docx_picture_run(r->parts,src,alt,width) && puts_b(b,"</w:p>");
        }
        case CAPTION:
            if(!parent->has_child || parent->pending) return reject(r,"Word 图注缺少图片或重复出现");
            parent->pending=true; return open_paragraph(r,f,"Caption",false);
        case CITATION: case BIB: {
            const char *id=attr(a,"id");
            if((e==CITATION && (!id || !*id)) || f->quotes || f->list_level || f->align)
                return reject(r,"Word 无法忠实保留此引用或书目所在的容器格式");
            return docx_csl(r->parts,id);
        }
        case A: return open_link(r,f,attr(a,"href"));
        case STRONG: f->run.bold=true; return true;
        case EM: f->run.italic=true; return true;
        case U: f->run.underline=true; return true;
        case MARK:
            f->run.yellow=style==NULL; f->run.fill[0]=0;
            if(!style) return true;
            if(!strncmp(style,"background-color:",17) && color_value(style+17,f->run.fill)) return true;
            return reject(r,"Word 无法忠实表示此高亮颜色");
        case SPAN:
            if(style && !strncmp(style,"color:",6) && color_value(style+6,f->run.color)) return true;
            return reject(r,"Word 无法忠实表示此文字颜色");
        case BR: return open_run(r,&f->run) && puts_b(b,"<w:br/></w:r>");
        default: return false;
    }
}
/* Expat can split a text node at every character reference and input buffer
 * boundary. Keep those fragments in one editable Word run. */
static bool flush_text(Reader *r) {
    size_t n=r->text.size;
    if(!n) return true;
    const char *s=r->text.data;
    Frame *f=&r->stack[r->depth-1];
    PublishBuffer *b=&r->parts->body;
    size_t i=0;
    open_run(r,&f->run);
    while(i<n && !b->failed) {
        if(s[i]=='\t') { puts_b(b,"<w:tab/>"); i++; }
        else if(s[i]=='\n' || s[i]=='\r') {
            if(s[i]=='\r' && i+1<n && s[i+1]=='\n') i++;
            puts_b(b,"<w:br/>"); i++;
        } else {
            size_t begin=i++;
            while(i<n && s[i]!='\n' && s[i]!='\r' && s[i]!='\t') i++;
            puts_b(b,"<w:t xml:space=\"preserve\">");
            if(!docx_xml(b,s+begin,i-begin)) return false;
            puts_b(b,"</w:t>");
        }
    }
    puts_b(b,"</w:r>");
    r->text.size=0;
    return !b->failed;
}
static void XMLCALL start(void *user,const char *name,const char **attributes) {
    Reader *r=user;
    if(!flush_text(r)) { reject(r,NULL); return; }
    if(!start_element(r,name,attributes)) reject(r,NULL);
}
static void XMLCALL close_element(void *user,const char *name) {
    Reader *r=user;
    Frame *f=&r->stack[r->depth-1];
    PublishBuffer *b=&r->parts->body;
    (void)name;
    if(!flush_text(r)) { reject(r,NULL); return; }
    if(heading(f->element)) put_format(b,"<w:bookmarkEnd w:id=\"%zu\"/></w:p>",f->bookmark);
    else switch(f->element) {
        case LI:
            if(f->pending) { open_paragraph(r,f,NULL,false); puts_b(b,"</w:p>"); }
            break;
        case P: case CAPTION: puts_b(b,"</w:p>"); break;
        case PRE:
            if(!f->has_child) { reject(r,"Word 代码块缺少正文"); return; }
            puts_b(b,"</w:p>"); break;
        case FIGURE:
            if(!f->has_child) { reject(r,"Word 图形缺少图片"); return; }
            break;
        case A: puts_b(b,"</w:hyperlink>"); break;
        case CODE: if(f->tagged_code) puts_b(b,"</w:sdtContent></w:sdt>"); break;
        default: break;
    }
    if(b->failed) reject(r,NULL);
    r->depth--;
}
static void XMLCALL characters(void *user,const char *s,int length) {
    Reader *r=user; Frame *f=&r->stack[r->depth-1]; size_t n=(size_t)length;
    if(!inline_parent(f->element) && f->element!=CODE) {
        for(size_t i=0;i<n;i++) if(!isspace((unsigned char)s[i])) {
            reject(r,"Word 正文含有段落以外的文字"); return;
        }
        return;
    }
    if(!putn(&r->text,s,n)) reject(r,NULL);
}
bool docx_convert_xhtml(DocxParts *parts,const char *xhtml) {
    if(!parts) return false;
    if(!xhtml || strlen(xhtml)>CE_PUBLISH_LIMIT) return docx_fail(parts,"Word 正文无效或过大");
    Reader r={.parts=parts};
    r.parser=XML_ParserCreate("UTF-8");
    if(!r.parser) return docx_fail(parts,"内存不足，无法准备 Word 正文");
    XML_SetUserData(r.parser,&r);
    XML_SetElementHandler(r.parser,start,close_element);
    XML_SetCharacterDataHandler(r.parser,characters);
    bool ok=XML_Parse(r.parser,"<manuscript>",12,XML_FALSE)==XML_STATUS_OK &&
        XML_Parse(r.parser,xhtml,(int)strlen(xhtml),XML_FALSE)==XML_STATUS_OK &&
        XML_Parse(r.parser,"</manuscript>",13,XML_TRUE)==XML_STATUS_OK;
    XML_ParserFree(r.parser);
    free(r.text.data);
    if(!ok) return r.failed?false:docx_fail(parts,"Word 正文包含无效 XML");
    if(r.last_anchor>r.headings) return docx_fail(parts,"Word 内部链接找不到章节书签");
    if(!parts->body.size) return puts_b(&parts->body,"<w:p/>") || docx_fail(parts,"无法创建空白 Word 文稿");
    return true;
}
