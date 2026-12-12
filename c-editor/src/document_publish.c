#include "publish_internal.h"
#include "document_table.h"
#include "document_internal.h"
#include "cJSON.h"
#include <expat.h>
#include "csl_json.h"
#include <ctype.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct { cJSON *reference; const char *note; } Footnote;
typedef struct {
    CePublishAtomHtml atom; void *context; CePublishImageUrl image; void *image_context;
    char *error; size_t capacity;
    CePublishFormat format;
    Footnote *notes;
    size_t count, allocated, next_reference;
    CePublishHeading heading;
    void *heading_context;
    size_t heading_count;
    bool has_content, xhtml;
    size_t headings;
} Publisher;
static bool publish_fail(Publisher *p,const char *message) {
    if(p->error && p->capacity) snprintf(p->error,p->capacity,"%s",message);
    return false;
}
static const cJSON *item(const cJSON *n,const char *key) { return cJSON_GetObjectItemCaseSensitive(n,key); }
static const char *value(const cJSON *n,const char *key) {
    const cJSON *v=item(n,key); return cJSON_IsString(v)?v->valuestring:"";
}
static const cJSON *find_mark(const cJSON *n, const char *type) {
    const cJSON *mark;
    cJSON_ArrayForEach(mark,item(n,"marks")) if (!strcmp(value(mark,"type"),type)) return mark;
    return NULL;
}
static cJSON *publish_text(const char *text) {
    cJSON *n=cJSON_CreateObject();
    if (n && cJSON_AddStringToObject(n,"type","text") && cJSON_AddStringToObject(n,"text",text)) return n;
    cJSON_Delete(n);
    return NULL;
}
/* Transfer ownership on success and release an unattached child on failure. */
static bool append_node(cJSON *array,cJSON *node) {
    if (cJSON_AddItemToArray(array,node)) return true;
    cJSON_Delete(node);
    return false;
}
static bool add_reference(Publisher *p, cJSON *out, const char *note) {
    if (p->count == p->allocated) {
        size_t capacity = p->allocated ? 2*p->allocated : 8;
        if (capacity > LIMIT/sizeof(Footnote)) return publish_fail(p,"脚注数量过多");
        Footnote *notes = realloc(p->notes,capacity*sizeof *notes);
        if (!notes) return false;
        p->notes=notes; p->allocated=capacity;
    }
    char label[32];
    snprintf(label,sizeof label,"[%zu]",p->count+1);
    cJSON *ref=publish_text(label);
    if (!append_node(out,ref)) return false;
    p->notes[p->count++]=(Footnote){ref,note};
    return true;
}
/* A phrase can span several text nodes after typing or formatting. Emit its
 * reference once, after the final visible node carrying the same note. */
static bool number_footnotes(Publisher *p, cJSON *block, cJSON *content) {
    cJSON *out=cJSON_CreateArray();
    if (!out) return false;
    const char *pending="";
    while (content->child) {
        cJSON *n=content->child;
        const cJSON *mark=find_mark(n,"notelabFootnote");
        const cJSON *note=item(item(mark,"attrs"),"note");
        if (mark && (!cJSON_IsString(note) || strlen(note->valuestring)>CE_FOOTNOTE_MAX_BYTES)) {
            publish_fail(p,"脚注内容必须是长度有效的文本");
            goto failed;
        }
        const char *next=note ? note->valuestring : "";
        if (*pending && strcmp(pending,next) && !add_reference(p,out,pending)) goto failed;
        pending=next;
        if (!append_node(out,cJSON_DetachItemViaPointer(content,n))) goto failed;
    }
    if (*pending && !add_reference(p,out,pending)) goto failed;
    if (cJSON_ReplaceItemInObjectCaseSensitive(block,"content",out)) return true;
failed:
    cJSON_Delete(out);
    return false;
}
/* Project a private snapshot. Remove empty containers only when their
 * contents were comments, preserving intentionally blank paragraphs. */
static bool prepare_annotations(Publisher *p, cJSON *n, unsigned depth, bool *omit) {
    if (depth>64) return publish_fail(p,"文档层级过深，无法发布");
    const char *t=value(n,"type");
    bool cell=!strcmp(t,"tableCell") || !strcmp(t,"tableHeader");
    *omit=find_mark(n,"notelabComment")!=NULL;
    if (*omit && !cell) return true;
    bool hidden_cell=*omit;
    bool inlines=!strcmp(t,"paragraph") || !strcmp(t,"heading") || !strcmp(t,"codeBlock");
    if (!inlines && !cell && strcmp(t,"table") && strcmp(t,"tableRow") &&
        strcmp(t,"doc") && strcmp(t,"blockquote") && strcmp(t,"listItem") &&
        strcmp(t,"orderedList") && strcmp(t,"bulletList") && strcmp(t,"taskList") && strcmp(t,"taskItem")) return true;
    cJSON *content=cJSON_GetObjectItemCaseSensitive(n,"content");
    bool removed=false, footnotes=false;
    for (cJSON *child=content ? content->child : NULL,*next; child; child=next) {
        next=child->next;
        bool hidden=hidden_cell;
        if (!hidden && !prepare_annotations(p,child,depth+1,&hidden)) return false;
        if (hidden) {
            cJSON_Delete(cJSON_DetachItemViaPointer(content,child));
            removed=true;
        } else if (inlines && find_mark(child,"notelabFootnote")) footnotes=true;
    }
    *omit=removed && !content->child;
    if (cell && *omit) {
        cJSON *blank=cJSON_CreateObject();
        if (!append_node(content,blank) || !cJSON_AddStringToObject(blank,"type","paragraph")) return false;
        *omit=false;
    }
    return !footnotes || number_footnotes(p,n,content);
}
static bool is_reference(const Publisher *p,const cJSON *node) {
    return p->next_reference<p->count && p->notes[p->next_reference].reference==node;
}
static bool render_reference(Publisher *p,PublishBuffer *b) {
    size_t n=++p->next_reference;
    char ref[112];
    if (p->format==CE_PUBLISH_HTML)
        snprintf(ref,sizeof ref,"<sup><a id=\"fnref-%zu\" href=\"#fn-%zu\">[%zu]</a></sup>",n,n,n);
    else snprintf(ref,sizeof ref,"[^%zu]",n);
    return puts_b(b,ref);
}
typedef enum { HTML_TEXT, XHTML_TEXT, MARKDOWN_TEXT, ATTRIBUTE, HTML_CODE, XHTML_CODE } EscapeMode;
static bool escape(PublishBuffer *b,const char *s,EscapeMode mode) {
    bool markdown=mode==MARKDOWN_TEXT;
    const char *begin=s;
    size_t last=b->table_cell && markdown ? strlen(s) : 0;
    while (last && (s[last-1]==' ' || s[last-1]=='\t')) --last;
    bool leading=true;
    for(;*s;s++) {
        bool space=*s==' ' || *s=='\t';
        if (b->table_cell && markdown && space && (leading || (size_t)(s-begin)>=last))
            puts_b(b,*s==' ' ? "&#32;" : "&#9;");
        else if(*s=='&') puts_b(b,"&amp;");
        else if(*s=='<') puts_b(b,"&lt;");
        else if(*s=='>') puts_b(b,"&gt;");
        else if(*s=='\"') puts_b(b,"&quot;");
        else if(*s=='\n') {
            switch(mode) {
                case HTML_TEXT: puts_b(b,"<br>"); break;
                case XHTML_TEXT: puts_b(b,"<br/>"); break;
                case MARKDOWN_TEXT: puts_b(b,"  \n"); break;
                case ATTRIBUTE: puts_b(b,"&#10;"); break;
                case HTML_CODE: case XHTML_CODE: puts_b(b,"\n"); break;
            }
        } else if(*s=='\t' && mode==ATTRIBUTE) puts_b(b,"&#9;");
        else if(*s=='\r' && (mode==ATTRIBUTE || mode==XHTML_CODE || mode==XHTML_TEXT)) puts_b(b,"&#13;");
        else {
            if(markdown && ((*s=='%' && s[1]=='%') || strchr("\\`*_{}[]()#+-.!|~=",*s))) puts_b(b,"\\");
            putn(b,s,1);
        }
        if (!space) leading=false;
    }
    return !b->failed;
}
static bool prefix_ci(const char *s,const char *prefix) {
    while(*prefix) {
        unsigned char c=(unsigned char)*s++;
        if(c>='A' && c<='Z') c=(unsigned char)(c+'a'-'A');
        if(c!=(unsigned char)*prefix++) return false;
    }
    return true;
}
bool ce_publish_safe_link(const char *s) {
    if(!s || !*s) return false;
    for(const unsigned char *v=(const unsigned char *)s;*v;v++)
        if(*v<0x20 || *v==0x7f || *v=='\\') return false;
    if(prefix_ci(s,"https://") || prefix_ci(s,"http://") || prefix_ci(s,"mailto:")) return true;
    /* Relative paths/fragments are safe only when they cannot conceal a scheme. */
    return !strchr(s,':') && *s!=' ';
}
static bool safe_color(const char *s) {
    size_t n=strlen(s);
    if(*s=='#') {
        if(n!=4 && n!=7 && n!=9) return false;
        for(size_t i=1;i<n;i++) if(!isxdigit((unsigned char)s[i])) return false;
        return true;
    }
    if(!n || n>24) return false;
    for(;*s;s++) if(!isalpha((unsigned char)*s)) return false;
    return true;
}
static bool html_node(Publisher *,PublishBuffer *,const cJSON *,unsigned);
static bool valid_block_child(Publisher *p,const cJSON *parent,const cJSON *child) {
    const char *type=value(parent,"type"),*ct=value(child,"type");
    if(!strcmp(type,"taskList")) return !strcmp(ct,"taskItem") || publish_fail(p,"待办列表结构无效");
    if(!strcmp(type,"bulletList") || !strcmp(type,"orderedList"))
        return !strcmp(ct,"listItem") || publish_fail(p,"列表结构无效");
    if(!strcmp(ct,"listItem") || !strcmp(ct,"taskItem") || !strcmp(ct,"doc") || !strcmp(ct,"text") || !strcmp(ct,"hardBreak"))
        return publish_fail(p,"文档块结构无效，请使用 JSON 保留原文");
    return true;
}
static bool markdown_code(PublishBuffer *b,const char *text) {
    size_t length=strlen(text), longest=0, run=0;
    for (size_t i=0;i<length;i++) {
        run=text[i]=='`' ? run+1 : 0;
        if (run>longest) longest=run;
    }
    bool pad=length && (text[0]=='`' || text[length-1]=='`' ||
        (text[0]==' ' && text[length-1]==' ' && strspn(text," ")!=length));
    for (size_t i=0;i<=longest;i++) puts_b(b,"`");
    if (pad) puts_b(b," ");
    if (!b->table_cell) puts_b(b,text);
    else {
        size_t slashes=0;
        for (const char *s=text; *s; ++s) {
            if (*s=='|') for (size_t i=0;i<=slashes;++i) puts_b(b,"\\");
            putn(b,s,1);
            slashes=*s=='\\' ? slashes+1 : 0;
        }
    }
    if (pad) puts_b(b," ");
    for (size_t i=0;i<=longest;i++) puts_b(b,"`");
    return !b->failed;
}
static bool inline_node(Publisher *p,PublishBuffer *b,const cJSON *node,const char *text,bool markdown,unsigned depth) {
    const char *type=value(node,"type");
    if(depth>64) return publish_fail(p,"文档层级过深，无法发布");
    if(!strcmp(type,"hardBreak")) return puts_b(b,markdown?"  \n":b->xhtml?"<br/>":"<br>");
    if(strcmp(type,"text") || !cJSON_IsString(item(node,"text")))
        return publish_fail(p,"包含不支持的行内内容，请使用 JSON 保留原文");
    if(b->xhtml && text[strspn(text," \t\r\n")]) p->has_content=true;
    const cJSON *marks=item(node,"marks"),*mark;
    if(marks && !cJSON_IsArray(marks)) return publish_fail(p,"无效的文本格式");
    bool html_marks=false,code=false;
    const char *href=NULL;
    size_t styles=0;
    cJSON_ArrayForEach(mark,marks) {
        const char *mt=value(mark,"type");
        if(!strcmp(mt,"notelabFootnote")) continue;
        styles++;
        if(!strcmp(mt,"code")) code=true;
        else if(!strcmp(mt,"link")) {
            if(href) html_marks=true;
            href=value(item(mark,"attrs"),"href");
            if(!ce_publish_safe_link(href)) return publish_fail(p,"包含不支持或不安全的链接，请先修改链接");
        }
        else if(strcmp(mt,"bold") && strcmp(mt,"italic") && strcmp(mt,"strike")) html_marks=true;
    }
    if(markdown && code && styles==1 && *text && !strpbrk(text,"\r\n"))
        return markdown_code(b,text);
    size_t len=strlen(text);
    bool md_marks=markdown && !code && !html_marks && len && !isspace((unsigned char)text[0]) && !isspace((unsigned char)text[len-1]);
    bool md_link=markdown && href && !html_marks && !code && len;
    if(md_link) puts_b(b,"[");
    cJSON_ArrayForEach(mark,marks) {
        const char *mt=value(mark,"type"); const cJSON *a=item(mark,"attrs");
        if(!strcmp(mt,"notelabFootnote")) continue;
        if(!strcmp(mt,"bold")) puts_b(b,md_marks?"**":"<strong>");
        else if(!strcmp(mt,"italic")) puts_b(b,md_marks?"*":"<em>");
        else if(!strcmp(mt,"code")) puts_b(b,"<code>");
        else if(!strcmp(mt,"strike")) puts_b(b,md_marks?"~~":"<del>");
        else if(!strcmp(mt,"underline")) puts_b(b,"<u>");
        else if(!strcmp(mt,"highlight") || !strcmp(mt,"textStyle")) {
            const char *color=value(a,"color");
            if(!strcmp(mt,"highlight") && !*color) puts_b(b,"<mark>");
            else {
                if(!safe_color(color)) return publish_fail(p,"包含无法安全发布的颜色格式");
                puts_b(b,!strcmp(mt,"highlight")?"<mark style=\"background-color:":"<span style=\"color:");
                escape(b,color,ATTRIBUTE); puts_b(b,"\">");
            }
        } else if(!strcmp(mt,"link")) {
            if(!md_link) { puts_b(b,"<a href=\""); escape(b,value(a,"href"),ATTRIBUTE); puts_b(b,"\">"); }
        } else return publish_fail(p,"包含不支持的文本格式，请使用 JSON 保留原文");
    }
    escape(b,text,markdown && !code?MARKDOWN_TEXT:b->xhtml?XHTML_TEXT:HTML_TEXT);
    for (mark=marks && marks->child ? marks->child->prev : NULL;mark;) {
        const char *mt=value(mark,"type");
        if (strcmp(mt,"notelabFootnote") && !(md_link && !strcmp(mt,"link")))
            puts_b(b,!strcmp(mt,"bold")?(md_marks?"**":"</strong>"):
                !strcmp(mt,"italic")?(md_marks?"*":"</em>"):
                !strcmp(mt,"strike")?(md_marks?"~~":"</del>"):
                !strcmp(mt,"code")?"</code>":!strcmp(mt,"underline")?"</u>":
                !strcmp(mt,"highlight")?"</mark>":!strcmp(mt,"link")?"</a>":"</span>");
        mark=mark==marks->child ? NULL : mark->prev;
    }
    if(md_link) {
        bool angle=strpbrk(href," ()")!=NULL;
        puts_b(b,angle?"](<":"](");
        if (b->table_cell && strchr(href,'|')) {
            for (const char *s=href;*s;++s) {
                if (*s=='|') puts_b(b,"\\");
                escape(b,(char[2]){*s,0},ATTRIBUTE);
            }
        } else escape(b,href,ATTRIBUTE);
        puts_b(b,angle?">)":")");
    }
    return !b->failed;
}
static bool inline_children(Publisher *p,PublishBuffer *b,const cJSON *node,bool md,unsigned depth) {
    const cJSON *content=item(node,"content");
    if(content && !cJSON_IsArray(content)) return publish_fail(p,"无效的段落内容");
    for (const cJSON *child=content ? content->child : NULL,*next;child;child=next) {
        next=child->next;
        if (is_reference(p,child)) {
            if (!render_reference(p,b)) return false;
            continue;
        }
        /* Keystrokes can occupy separate text nodes. Join equal marked runs
         * before choosing Markdown fences or emphasis delimiters. */
        const cJSON *marks=item(child,"marks");
        const char *text=value(child,"text");
        PublishBuffer joined={0};
        if (marks && marks->child && !strcmp(value(child,"type"),"text")) {
            while (next && !is_reference(p,next) && !strcmp(value(next,"type"),"text") &&
                   cJSON_Compare(marks,item(next,"marks"),true)) {
                if (!joined.data) puts_b(&joined,text);
                puts_b(&joined,value(next,"text"));
                next=next->next;
            }
        }
        bool ok=!joined.failed && inline_node(p,b,child,joined.data ? joined.data : text,md,depth+1);
        free(joined.data);
        if (!ok) return false;
    }
    return !b->failed;
}
/* The callback returns safe HTML. Convert its HTML void-element syntax and
 * nonbreaking spaces, retaining quoted attributes and literal escaped markup.
 * The complete chapter is subsequently checked by a namespace-aware parser. */
static bool xhtml_atom(PublishBuffer *b,const char *s) {
    while(*s && !b->failed) {
        size_t n=strcspn(s,"<&");
        putn(b,s,n); s+=n;
        if(!*s) break;
        if(*s=='&') {
            if(!strncmp(s,"&nbsp;",6)) { puts_b(b,"&#160;"); s+=6; }
            else putn(b,s++,1);
            continue;
        }
        if(!strncmp(s,"<!--",4)) {
            const char *end=strstr(s+4,"-->");
            if(!end) return false;
            s=end+3; continue;
        }
        const char *end=s+1;
        char quote=0;
        for(;*end;end++) {
            if(quote) { if(*end==quote) quote=0; }
            else if(*end=='\'' || *end=='"') quote=*end;
            else if(*end=='>') break;
        }
        if(!*end || s[1]=='!' || s[1]=='?') return false;
        size_t name=strcspn(s+1," \t\r\n/>");
        static const char *const void_tags[]={"area","base","br","col","embed","hr","img","input",
                                             "link","meta","param","source","track","wbr"};
        bool empty=false;
        for(size_t i=0;i<sizeof void_tags/sizeof *void_tags;i++)
            if(name==strlen(void_tags[i]) && !memcmp(s+1,void_tags[i],name)) { empty=true; break; }
        putn(b,s,(size_t)(end-s));
        if(empty && end[-1]!='/') puts_b(b,"/");
        puts_b(b,">"); s=end+1;
    }
    return !b->failed;
}
static bool atom(Publisher *p,PublishBuffer *b,const cJSON *node) {
    if(!p->atom) return publish_fail(p,"引用尚未重新计算，无法发布；请检查文献来源");
    char *html=p->atom(p->context,node,p->error,p->capacity);
    if(!html) return false;
    if(*html) p->has_content=true;
    bool ok=p->heading?xhtml_atom(b,html):puts_b(b,html);
    free(html);
    return ok || publish_fail(p,"引用内容无法转换为有效的出版标记");
}
static bool image_node(Publisher *p,PublishBuffer *b,const cJSON *node) {
    const cJSON *attrs=item(node,"attrs"),*width=item(attrs,"width");
    const char *alt=value(attrs,"alt"),*caption=value(attrs,"caption");
    if(!p->image) return publish_fail(p,"图片需要本地资源解析器，未导出");
    if((item(attrs,"alt") && !cJSON_IsString(item(attrs,"alt"))) ||
       (item(attrs,"caption") && !cJSON_IsString(item(attrs,"caption"))) ||
       (width && (!cJSON_IsNumber(width) || !isfinite(width->valuedouble) || width->valuedouble<0 ||
       width->valuedouble>2400 || width->valuedouble!=width->valueint))) return publish_fail(p,"图片属性无效");
    char *url=p->image(p->image_context,node,p->error,p->capacity); if(!url) return false;
    /* Resolver owns trusted generated data/relative URLs. Arbitrary imported
       image URLs never reach this point without explicit resolution. */
    bool safe=!strncmp(url,"data:image/png;base64,",22) || !strncmp(url,"data:image/jpeg;base64,",23) ||
        !strncmp(url,"data:image/bmp;base64,",22) || (!strncmp(url,"assets/",7) && ce_publish_safe_link(url));
    if(!safe) { free(url); return publish_fail(p,"图片发布地址无效"); }
    p->has_content=true;
    if(p->xhtml && strncmp(url,"assets/",7)) {
        free(url); return publish_fail(p,"图片须打包为本地资源");
    }
    puts_b(b,"<figure><img src=\""); escape(b,url,ATTRIBUTE); free(url); puts_b(b,"\" alt=\"");
    if(p->heading) xml_escape(b,alt);
    else escape(b,alt,p->xhtml?ATTRIBUTE:HTML_TEXT);
    puts_b(b,"\" style=\"max-width:100%;height:auto\"");
    if(width && width->valueint) { char n[40]; snprintf(n,sizeof n," width=\"%d\"",width->valueint); puts_b(b,n); }
    puts_b(b,p->xhtml?"/>":">");
    if(*caption) { puts_b(b,"<figcaption>"); escape(b,caption,p->xhtml?XHTML_TEXT:HTML_TEXT); puts_b(b,"</figcaption>"); }
    return puts_b(b,"</figure>\n");
}
static bool code_text(Publisher *p,PublishBuffer *b,const cJSON *node,bool html) {
    const cJSON *children=item(node,"content"),*child;
    if(children && !cJSON_IsArray(children)) return publish_fail(p,"代码块内容无效");
    cJSON_ArrayForEach(child,children) {
        const char *type=value(child,"type"),*text=value(child,"text");
        if (is_reference(p,child)) {
            if (!render_reference(p,b)) return false;
            continue;
        }
        if(!strcmp(type,"hardBreak")) { puts_b(b,"\n"); continue; }
        if(strcmp(type,"text") || !cJSON_IsString(item(child,"text"))) return publish_fail(p,"代码块格式无效");
        if(b->xhtml && text[strspn(text," \t\r\n")]) p->has_content=true;
        const cJSON *mark;
        cJSON_ArrayForEach(mark,item(child,"marks"))
            if(strcmp(value(mark,"type"),"notelabFootnote")) return publish_fail(p,"代码块格式无效");
        if(!html) puts_b(b,text);
        else escape(b,text,p->xhtml?XHTML_CODE:HTML_CODE);
    }
    return !b->failed;
}
static bool heading_anchor(Publisher *p,PublishBuffer *b,int level,const cJSON *content) {
    char id[48];
    snprintf(id,sizeof id,"heading-%zu",++p->heading_count);
    PublishBuffer label={0};
    const cJSON *child;
    cJSON_ArrayForEach(child,content)
        puts_b(&label,!strcmp(value(child,"type"),"hardBreak")?" ":value(child,"text"));
    const char *text=label.data?label.data:"";
    bool ok=!label.failed && p->heading(p->heading_context,level,id,text[strspn(text," \t\r\n")]?text:"无标题");
    free(label.data);
    return ok && puts_b(b," id=\"") && puts_b(b,id) && puts_b(b,"\"");
}
typedef struct { Publisher *publisher; PublishBuffer *out; unsigned depth; } TablePublication;
static bool table_tag(void *context,const char *s) {
    TablePublication *t=context;
    return puts_b(t->out,s);
}
static bool table_paragraph(void *context,const cJSON *p,bool compact) {
    TablePublication *t=context;
    if (compact && !*value(item(p,"attrs"),"textAlign"))
        return inline_children(t->publisher,t->out,p,false,t->depth+3);
    return html_node(t->publisher,t->out,p,t->depth+3);
}
static bool html_table(Publisher *p,PublishBuffer *b,const cJSON *node,unsigned depth) {
    TablePublication t={p,b,depth};
    p->has_content=true;
    return ce_table_write_html(node,&(CeTableHtml){&t,table_tag,NULL,table_paragraph}) && puts_b(b,"\n");
}
static bool html_node(Publisher *p,PublishBuffer *b,const cJSON *node,unsigned depth) {
    if(depth>64) return publish_fail(p,"文档层级过深，无法发布");
    const char *type=value(node,"type"),*tag=NULL; char heading[8];
    const cJSON *attrs=item(node,"attrs"),*content=item(node,"content"),*child;
    if(!strcmp(type,"zoteroCitationBlock") || !strcmp(type,"zoteroEndnoteSection")) return atom(p,b,node);
    if(!strcmp(type,"image")) return image_node(p,b,node);
    if(!strcmp(type,"table")) return html_table(p,b,node,depth);
    if(!strcmp(type,"horizontalRule")) p->has_content=true;
    if(!strcmp(type,"horizontalRule")) return puts_b(b,p->xhtml?"<hr/>\n":"<hr>\n");
    if(!strcmp(type,"codeBlock")) {
        const char *lang=value(attrs,"language");
        puts_b(b,"<pre><code");
        if(p->xhtml && *lang) {
            puts_b(b," class=\"language-"); escape(b,lang,ATTRIBUTE); puts_b(b,"\"");
        }
        return puts_b(b,">") && code_text(p,b,node,true) && puts_b(b,"</code></pre>\n");
    }
    if(!strcmp(type,"blockquote")) tag="blockquote";
    else if(!strcmp(type,"paragraph")) tag="p";
    else if(!strcmp(type,"heading")) {
        const cJSON *level=item(attrs,"level");
        if(!cJSON_IsNumber(level) || level->valuedouble<1 || level->valuedouble>6 || level->valueint!=level->valuedouble)
            return publish_fail(p,"标题级别无效");
        snprintf(heading,sizeof heading,"h%d",level->valueint); tag=heading;
    } else if(!strcmp(type,"bulletList") || !strcmp(type,"taskList")) tag="ul";
    else if(!strcmp(type,"orderedList")) tag="ol";
    else if(!strcmp(type,"listItem") || !strcmp(type,"taskItem")) tag="li";
    else if(strcmp(type,"doc") || depth) return publish_fail(p,"包含不支持的文档结构，请使用 JSON 保留原文");
    if(tag) {
        puts_b(b,"<"); puts_b(b,tag);
        if(p->xhtml && !p->heading && !strcmp(type,"heading")) {
            char id[48];
            snprintf(id,sizeof id," id=\"section-%zu\"",++p->headings);
            puts_b(b,id);
        }
        if(!strcmp(type,"taskList")) puts_b(b," class=\"task-list\"");
        if(!strcmp(type,"taskItem")) puts_b(b," class=\"task-item\"");
        if(p->heading && tag==heading && heading[1]<='2' &&
           !heading_anchor(p,b,heading[1]-'0',content)) return false;
        const char *align=value(attrs,"textAlign");
        if(*align) {
            if(strcmp(align,"left") && strcmp(align,"right") && strcmp(align,"center") && strcmp(align,"justify"))
                return publish_fail(p,"不支持的对齐方式");
            puts_b(b," style=\"text-align:"); puts_b(b,align); puts_b(b,"\"");
        }
        if(!strcmp(type,"orderedList") && item(attrs,"start")) {
            const cJSON *start=item(attrs,"start"); char n[40];
            if(!cJSON_IsNumber(start) || start->valuedouble<0 || start->valuedouble>999999999 || start->valueint!=start->valuedouble)
                return publish_fail(p,"列表起始编号无效");
            snprintf(n,sizeof n," start=\"%d\"",start->valueint); puts_b(b,n);
        }
        puts_b(b,">");
        if(!strcmp(type,"taskItem")) {
            puts_b(b,"<input type=\"checkbox\" disabled=\"disabled\"");
            if(cJSON_IsTrue(item(attrs,"checked"))) puts_b(b," checked=\"checked\"");
            puts_b(b,"/> ");
        }
    }
    if(!strcmp(type,"paragraph") || !strcmp(type,"heading")) {
        if(!inline_children(p,b,node,false,depth)) return false;
    } else {
        if(content && !cJSON_IsArray(content)) return publish_fail(p,"无效的文档内容");
        cJSON_ArrayForEach(child,content) {
            if(!valid_block_child(p,node,child)) return false;
            if(!html_node(p,b,child,depth+1)) return false;
        }
    }
    if(tag) { puts_b(b,"</"); puts_b(b,tag); puts_b(b,">\n"); }
    return !b->failed;
}
/* A GFM delimiter row describes a whole column. Use the first explicit
 * alignment in that column, starting with its heading. */
static bool pipe_paragraph(const cJSON *p,bool authoring) {
    if (!p || p->next || *value(item(p,"attrs"),"textAlign")) return false;
    const cJSON *run,*mark;
    cJSON_ArrayForEach(run,item(p,"content")) {
        const char *text=value(run,"text");
        if (strcmp(value(run,"type"),"text") || strpbrk(text,"\r\n")) return false;
        unsigned styles=0;
        bool code=false;
        cJSON_ArrayForEach(mark,item(run,"marks")) {
            const char *type=value(mark,"type");
            if (!strcmp(type,"notelabFootnote") && !authoring) continue;
            ++styles;
            if (!strcmp(type,"code")) code=true;
            else if (strcmp(type,"bold") && strcmp(type,"italic") && strcmp(type,"strike") &&
                     strcmp(type,"link")) return false;
        }
        if (code && styles>1) return false;
        if (styles && !code && *text && (isspace((unsigned char)*text) ||
            isspace((unsigned char)text[strlen(text)-1]))) return false;
    }
    return true;
}
static bool editable_html_cell(PublishBuffer *b,const cJSON *cell) {
    char *html=ce_document_cell_html(cell);
    if (!html) return false;
    /* A paragraph fragment remains on one pipe row. Numeric entities also
     * work inside quoted HTML attributes and inline code. */
    for (const char *s=html;*s && !b->failed;++s) {
        if (*s=='|') puts_b(b,"&#124;");
        else if (*s=='\n') puts_b(b,"&#10;");
        else if (*s=='\r') puts_b(b,"&#13;");
        else putn(b,s,1);
    }
    free(html);
    return !b->failed;
}
static bool markdown_table(Publisher *p,PublishBuffer *b,const cJSON *node,unsigned depth,bool authoring) {
    const cJSON *rows=item(node,"content"),*header=rows->child,*row,*cell;
    const char *align[CE_TABLE_MAX_COLS]={0};
    bool pipe=true;
    cJSON_ArrayForEach(row,rows) {
        size_t i=0;
        cJSON_ArrayForEach(cell,item(row,"content")) {
            const char *a=value(item(cell,"attrs"),"textAlign");
            if (!align[i] || !*align[i]) align[i]=a;
            if (!authoring && !pipe_paragraph(item(cell,"content")->child,false)) pipe=false;
            ++i;
        }
    }
    if (!pipe) return html_table(p,b,node,depth) && puts_b(b,"\n");
    cJSON_ArrayForEach(row,rows) {
        puts_b(b,"|");
        cJSON_ArrayForEach(cell,item(row,"content")) {
            puts_b(b," ");
            b->table_cell=true;
            const cJSON *para=item(cell,"content")->child;
            bool ok=authoring && !pipe_paragraph(para,true) ? editable_html_cell(b,cell) :
                    inline_children(p,b,para,true,depth+3);
            b->table_cell=false;
            if (!ok) return false;
            puts_b(b," |");
        }
        puts_b(b,"\n");
        if (row==header) {
            puts_b(b,"|");
            size_t i=0;
            cJSON_ArrayForEach(cell,item(row,"content")) {
                const char *a=align[i++];
                puts_b(b,!strcmp(a,"center") ? " :---: |" : !strcmp(a,"right") ? " ---: |" :
                         !strcmp(a,"left") ? " :--- |" : " --- |");
            }
            puts_b(b,"\n");
        }
    }
    return puts_b(b,"\n");
}
char *ce_document_table_source(const CeDocument *doc,size_t index) {
    const cJSON *table=ce_document_block_node(doc,index);
    if (strcmp(value(table,"type"),"table")) return NULL;
    Publisher p={.format=CE_PUBLISH_MARKDOWN};
    PublishBuffer b={0};
    if (!markdown_table(&p,&b,table,0,true)) { free(b.data); return NULL; }
    while (b.size && b.data[b.size-1]=='\n') b.data[--b.size]=0;
    return b.data;
}
static bool markdown_node(Publisher *p,PublishBuffer *b,const cJSON *node,unsigned depth) {
    if(depth>64) return publish_fail(p,"文档层级过深，无法发布");
    const char *type=value(node,"type"); const cJSON *attrs=item(node,"attrs"),*content=item(node,"content"),*child;
    if(!strcmp(type,"image")) return image_node(p,b,node) && puts_b(b,"\n");
    if(!strcmp(type,"table")) return markdown_table(p,b,node,depth,false);
    if(!strcmp(type,"horizontalRule")) return puts_b(b,"---\n\n");
    if(!strcmp(type,"codeBlock")) {
        const char *lang=value(attrs,"language"); size_t language_length=strlen(lang);
        if(language_length>64) return publish_fail(p,"代码语言标识过长");
        for(const char *c=lang;*c;c++) if(!isalnum((unsigned char)*c) && !strchr("_+-.",*c)) return publish_fail(p,"代码语言标识无效");
        PublishBuffer raw={0}; if(!code_text(p,&raw,node,false)) { free(raw.data); return false; }
        size_t longest=0,run=0; for(size_t i=0;i<raw.size;i++) { run=raw.data[i]=='`'?run+1:0; if(run>longest) longest=run; }
        size_t fence=longest<3?3:longest+1;
        for(size_t i=0;i<fence;i++) puts_b(b,"`");
        puts_b(b,lang); puts_b(b,"\n");
        if(raw.size) putn(b,raw.data,raw.size);
        if(!raw.size || raw.data[raw.size-1]!='\n') puts_b(b,"\n");
        free(raw.data); for(size_t i=0;i<fence;i++) puts_b(b,"`"); return puts_b(b,"\n\n");
    }
    if(!strcmp(type,"blockquote")) {
        PublishBuffer quote={0}; bool ok=true;
        cJSON_ArrayForEach(child,content) if(!valid_block_child(p,node,child) || !markdown_node(p,&quote,child,depth+1)) { ok=false; break; }
        if(ok) { puts_b(b,"> "); for(size_t i=0;i<quote.size;i++) { putn(b,quote.data+i,1); if(quote.data[i]=='\n' && i+1<quote.size) puts_b(b,"> "); } puts_b(b,"\n"); }
        free(quote.data); return ok && !b->failed;
    }
    if(!strcmp(type,"zoteroCitationBlock") || !strcmp(type,"zoteroEndnoteSection") || *value(attrs,"textAlign"))
        return html_node(p,b,node,depth) && puts_b(b,"\n");
    if(!strcmp(type,"paragraph") || !strcmp(type,"heading")) {
        if(!strcmp(type,"heading")) {
            const cJSON *level=item(attrs,"level");
            if(!cJSON_IsNumber(level) || level->valuedouble<1 || level->valuedouble>6 || level->valueint!=level->valuedouble)
                return publish_fail(p,"标题级别无效");
            for(int i=0;i<level->valueint;i++) puts_b(b,"#");
            puts_b(b," ");
        }
        return inline_children(p,b,node,true,depth) && puts_b(b,"\n\n");
    }
    if(content && !cJSON_IsArray(content)) return publish_fail(p,"无效的文档内容");
    if(!strcmp(type,"bulletList") || !strcmp(type,"orderedList") || !strcmp(type,"taskList")) {
        bool ordered=!strcmp(type,"orderedList"), task=!strcmp(type,"taskList");
        int number=1;
        const cJSON *start=item(attrs,"start");
        if(ordered && start) {
            if(!cJSON_IsNumber(start) || start->valuedouble<0 || start->valuedouble>999999999 || start->valueint!=start->valuedouble)
                return publish_fail(p,"列表起始编号无效");
            number=start->valueint;
        }
        cJSON_ArrayForEach(child,content) {
            if(!valid_block_child(p,node,child)) return false;
            PublishBuffer nested={0};
            bool ok=markdown_node(p,&nested,child,depth+1);
            if(!ok) { free(nested.data); return false; }
            char marker[32]; snprintf(marker,sizeof marker,ordered?"%d. ":"- ",number);
            size_t pad=strlen(marker),end=nested.size;
            while(end && nested.data[end-1]=='\n') --end;
            puts_b(b,marker);
            if(task)
                puts_b(b,cJSON_IsTrue(item(item(child,"attrs"),"checked"))?"[x] ":"[ ] ");
            for(size_t i=0;i<end;i++) {
                putn(b,nested.data+i,1);
                if(nested.data[i]=='\n' && i+1<end && (!task || nested.data[i+1]!='\n'))
                    for(size_t j=0;j<pad;j++) puts_b(b," ");
            }
            puts_b(b,task && child->next?"\n":"\n\n"); free(nested.data);
            if(ordered && number==999999999 && child->next) return publish_fail(p,"列表编号过大");
            ++number;
        }
        return !b->failed;
    }
    if(strcmp(type,"listItem") && strcmp(type,"taskItem") && (strcmp(type,"doc") || depth))
        return publish_fail(p,"包含不支持的文档结构，请使用 JSON 保留原文");
    cJSON_ArrayForEach(child,content) {
        if(!strcmp(type,"taskItem") && !strcmp(value(child,"type"),"taskList") &&
           b->size>=2 && !memcmp(b->data+b->size-2,"\n\n",2))
            b->data[--b->size]=0;
        if(!valid_block_child(p,node,child) || !markdown_node(p,b,child,depth+1)) return false;
    }
    return !b->failed;
}
#define XHTML_NS "http://www.w3.org/1999/xhtml"
typedef struct {
    XML_Parser parser;
    size_t headings, notes;
    bool inside_link;
    const char *problem;
} XhtmlCheck;

static bool xhtml_link_target(const char *href,size_t headings,size_t notes) {
    if(!ce_publish_safe_link(href)) return false;
    if(prefix_ci(href,"http://") || prefix_ci(href,"https://")) {
        const char *host=strstr(href,"://")+3;
        return *host && *host!='/' && *host!='?' && *host!='#';
    }
    if(prefix_ci(href,"mailto:")) return href[7]!=0;
    size_t prefix=9;
    if(!strncmp(href,"#fn-",4)) { prefix=4; headings=notes; }
    else if(!strncmp(href,"#fnref-",7)) { prefix=7; headings=notes; }
    else if(strncmp(href,"#section-",9)) return false;
    if(href[prefix]<'1' || href[prefix]>'9') return false;
    size_t n=0;
    for(const char *p=href+prefix;*p;p++) {
        if(*p<'0' || *p>'9' || n>headings/10) return false;
        n=n*10+(unsigned)(*p-'0');
    }
    return n<=headings;
}
static bool xhtml_link_encoding(const char *href) {
    for(const unsigned char *p=(const unsigned char *)href;*p;p++) {
        if(*p<=0x20) return false;
        if(*p=='%') {
            if(!isxdigit(p[1]) || !isxdigit(p[2])) return false;
            p+=2;
        }
    }
    return true;
}

static void XMLCALL xhtml_start(void *context,const char *name,const char **attributes) {
    if(strcmp(name,XHTML_NS "|a")) return;
    XhtmlCheck *check=context;
    if(check->inside_link) check->problem="导出文档不支持嵌套的链接";
    check->inside_link=true;
    for(size_t i=0;attributes[i];i+=2) {
        if(strcmp(attributes[i],"href")) continue;
        if(!xhtml_link_encoding(attributes[i+1]))
            check->problem="链接含空白或无效的百分号编码，请将空格写为 %20，百分号写为 %25";
        else if(!xhtml_link_target(attributes[i+1],check->headings,check->notes))
            check->problem="链接找不到目标，请使用完整网址、邮件地址或本稿的 #section-N 章节链接";
    }
    if(check->problem) XML_StopParser(check->parser,XML_FALSE);
}
static void XMLCALL xhtml_end(void *context,const char *name) {
    if(!strcmp(name,XHTML_NS "|a")) ((XhtmlCheck *)context)->inside_link=false;
}

/* XML 1.0 also restricts Unicode characters in text and attributes. Check
 * the assembled fragment, including fresh citation/bibliography markup, in
 * the namespace in which the packaging layer will embed it. */
static bool validate_xhtml(Publisher *p,const PublishBuffer *body) {
    XhtmlCheck check={.parser=XML_ParserCreateNS("UTF-8",'|'),.headings=p->headings,.notes=p->count};
    if(!check.parser) return publish_fail(p,"内存不足，无法校验出版正文");
    XML_SetUserData(check.parser,&check);
    XML_SetElementHandler(check.parser,xhtml_start,xhtml_end);
    const char root[]="<body xmlns=\"" XHTML_NS "\">";
    bool ok=XML_Parse(check.parser,root,(int)sizeof root-1,XML_FALSE)==XML_STATUS_OK;
    for(size_t offset=0;ok && offset<body->size;) {
        size_t chunk=body->size-offset;
        if(chunk>32768) chunk=32768;
        ok=XML_Parse(check.parser,body->data+offset,(int)chunk,XML_FALSE)==XML_STATUS_OK;
        offset+=chunk;
    }
    if(ok) ok=XML_Parse(check.parser,"</body>",7,XML_TRUE)==XML_STATUS_OK;
    XML_ParserFree(check.parser);
    return ok || publish_fail(p,check.problem?check.problem:"正文或引文含有 XML 不支持的字符或格式，无法导出文档");
}
static bool footnote_footer(Publisher *p, PublishBuffer *b) {
    if (!p->count) return true;
    bool html=p->format==CE_PUBLISH_HTML;
    if (html) puts_b(b,b->xhtml?"<section class=\"notelab-footnotes\"><hr/><ol>":"<section class=\"notelab-footnotes\"><hr><ol>");
    for (size_t i=0;i<p->count;i++) {
        char marker[80];
        snprintf(marker,sizeof marker,html ? "<li id=\"fn-%zu\">" : "[^%zu]: ",i+1);
        puts_b(b,marker);
        const char *note=p->notes[i].note;
        if (html) {
            escape(b,note,b->xhtml?XHTML_TEXT:HTML_TEXT);
            snprintf(marker,sizeof marker," <a href=\"#fnref-%zu\">↩</a></li>",i+1);
            puts_b(b,marker);
        } else {
            for (;*note;note++) {
                if (*note=='\r' || *note=='\n') {
                    if (*note=='\r' && note[1]=='\n') note++;
                    puts_b(b,"\n    ");
                } else {
                    char byte[]={*note,0};
                    escape(b,byte,MARKDOWN_TEXT);
                }
            }
            puts_b(b,"\n");
        }
    }
    return html ? puts_b(b,"</ol></section>\n") : !b->failed;
}
static bool preview_footer(Publisher *p,cJSON *root) {
    if (!p->count) return true;
    cJSON *blocks=cJSON_GetObjectItemCaseSensitive(root,"content");
    if (!cJSON_IsArray(blocks)) return false;
    cJSON *rule=cJSON_CreateObject();
    if (!append_node(blocks,rule)) return false;
    if (!cJSON_AddStringToObject(rule,"type","horizontalRule")) return false;
    for (size_t i=0;i<p->count;i++) {
        cJSON *para=cJSON_CreateObject();
        if (!append_node(blocks,para)) return false;
        if (!cJSON_AddStringToObject(para,"type","paragraph")) return false;
        cJSON *content=cJSON_AddArrayToObject(para,"content");
        char label[32]; snprintf(label,sizeof label,"[%zu] ",i+1);
        if (!content || !append_node(content,publish_text(label)) ||
            !append_node(content,publish_text(p->notes[i].note))) return false;
    }
    return true;
}
char *ce_document_publish(const CeDocument *document,CePublishFormat format,CePublishAtomHtml resolver,
                          void *context,char *error,size_t capacity) {
    return ce_document_publish_images(document,format,resolver,context,NULL,NULL,error,capacity);
}
static char *publish(const CeDocument *document,CePublishFormat format,CePublishAtomHtml resolver,
                     void *context,CePublishImageUrl images,void *image_context,char *error,size_t capacity,
                     CeDocument *preview,CePublishHeading heading,void *heading_context) {
    Publisher p={.atom=resolver,.context=context,.image=images,.image_context=image_context,.error=error,
                 .capacity=capacity,.format=format,.heading=heading,.heading_context=heading_context};
    p.xhtml=heading!=NULL || format==CE_PUBLISH_XHTML;
    if(p.xhtml) p.format=CE_PUBLISH_HTML;
    PublishBuffer out={.xhtml=p.xhtml};
    if(error && capacity) *error=0;
    if(!document) { publish_fail(&p,"没有可发布的文档"); return NULL; }
    char *json=ce_document_export_json(document);
    if(!json || strlen(json)>LIMIT) { free(json); publish_fail(&p,"文档过大或内存不足，未发布"); return NULL; }
    cJSON *root=cJSON_Parse(json); free(json);
    bool omit=false;
    bool ok=root && !strcmp(value(root,"type"),"doc") && prepare_annotations(&p,root,0,&omit);
    if (ok && omit) cJSON_DeleteItemFromObjectCaseSensitive(root,"content");
    ok=ok &&
        (p.format==CE_PUBLISH_HTML?html_node(&p,&out,root,0):
         format==CE_PUBLISH_MARKDOWN && markdown_node(&p,&out,root,0)) &&
        footnote_footer(&p,&out) && puts_b(&out,"");
    if(ok && format==CE_PUBLISH_XHTML) ok=validate_xhtml(&p,&out);
    if(ok && heading && !p.has_content) ok=publish_fail(&p,"EPUB 章节没有可发布的内容");
    if (ok && preview) {
        char *projected=preview_footer(&p,root) ? ce_csl_json_print_exact_with_limit(root,LIMIT) : NULL;
        ok=projected && ce_document_import(preview,projected,CE_FORMAT_JSON,error,capacity);
        cJSON_free(projected);
    }
    free(p.notes); cJSON_Delete(root);
    if(!ok) {
        free(out.data);
        if(!error || !capacity || !*error) publish_fail(&p,"内存不足、输出过大或格式无效，未发布");
        return NULL;
    }
    return out.data;
}
char *ce_document_publish_images(const CeDocument *document,CePublishFormat format,CePublishAtomHtml resolver,
                                 void *context,CePublishImageUrl images,void *image_context,char *error,size_t capacity) {
    return publish(document,format,resolver,context,images,image_context,error,capacity,NULL,NULL,NULL);
}
char *ce_document_publish_xhtml(const CeDocument *doc,CePublishAtomHtml atom,void *context,
                                CePublishImageUrl image,void *images,CePublishHeading heading,
                                void *heading_context,char *error,size_t capacity) {
    return publish(doc,CE_PUBLISH_HTML,atom,context,image,images,error,capacity,NULL,heading,heading_context);
}
bool ce_document_prepare_publish_preview(CeDocument *snapshot,CePublishAtomHtml resolver,void *context,
                                         CePublishImageUrl images,void *image_context,char *error,size_t capacity) {
    char *html=publish(snapshot,CE_PUBLISH_HTML,resolver,context,images,image_context,error,capacity,snapshot,NULL,NULL);
    if (!html) return false;
    free(html);
    return true;
}

char *ce_document_publish_html_page_styled(const char *body,const char *title,CeExportStyle style,const char *custom_css) {
    const char *css=ce_publish_style_css(style);
    if(!body || !css || (custom_css && !ce_publish_style_validate_css(custom_css,strlen(custom_css),NULL,0))) return NULL;
    PublishBuffer b={0};
    puts_b(&b,"<!doctype html>\n<html><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">");
    if(title) { puts_b(&b,"<title>"); xml_escape(&b,title); puts_b(&b,"</title>"); }
    puts_b(&b,"<style>"); puts_b(&b,css);
    if(custom_css && *custom_css) { puts_b(&b,"\n"); puts_b(&b,custom_css); }
    puts_b(&b,"</style></head><body>\n"); puts_b(&b,body); puts_b(&b,"</body></html>\n");
    if(b.failed) { free(b.data); return NULL; }
    return b.data;
}
char *ce_document_publish_html_page(const char *body) {
    return ce_document_publish_html_page_styled(body,NULL,CE_EXPORT_STYLE_BLOG,NULL);
}
