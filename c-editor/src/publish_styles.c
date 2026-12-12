#include "publish_styles.h"
#include "bundle_archive.h"
#include "csl_unicode.h"
#include "note_store.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TASK_RULES ".task-list{list-style:none}.task-item>input:first-child+p{display:inline}"
static const char blog_css[] =
        "*{box-sizing:border-box}html{color:#1e2430;background:#fff}body{max-width:768px;margin:0 auto;padding:24px;font:20px/1.5 system-ui,sans-serif;overflow-wrap:anywhere}"
        "h1,h2,h3,h4,h5,h6{line-height:1.25;margin:1.2em 0 .55em}p,ul,ol,pre,blockquote,figure{margin:0 0 1em}"
        "blockquote{border-left:3px solid #9bb4a7;padding:.4em 1em;background:#f3f6f4}blockquote p:last-child{margin-bottom:0}"
        "pre{background:#f0f3f7;padding:16px;border-radius:6px;white-space:pre-wrap;overflow-wrap:anywhere}code{font-family:ui-monospace,monospace}"
        "img{max-width:100%;height:auto}figure{margin-left:0;margin-right:0}figcaption{font-size:.8em;color:#59666d;margin-top:.4em}"
        "a{color:#1f5fc6;text-decoration:underline}hr{border:0;border-top:1px solid #aab7b1;margin:1.5em 0}"
        "@media(max-width:440px){body{padding:24px;font-size:20px}}" TASK_RULES;

#define MEDIA_RULES "img{max-width:100%;height:auto}figure{margin:1em 0}figcaption{font-size:.85em}" \
                    "pre{white-space:pre-wrap;overflow-wrap:anywhere}code{font-family:monospace}" TASK_RULES
static const char book_css[] =
    "body{max-width:36em;margin:2em auto;padding:0 1.2em;color:#312c27;font:1.15em/1.9 serif}"
    "p{text-indent:2em;margin:0}h1,h2,h3{line-height:1.4;margin:1.8em 0 .8em}"
    "h1{text-align:center}blockquote{margin:1.4em 2em}li p,blockquote p,.notelab-footnotes p{text-indent:0}"
    MEDIA_RULES;
static const char academic_css[] =
    "body{max-width:44em;margin:2em auto;padding:0 1.5em;color:#17191c;font:1em/1.65 serif}"
    "h1,h2,h3,h4{font-family:sans-serif;line-height:1.3}h2{border-bottom:1px solid #777}"
    "p{margin:.7em 0}.references{border-top:1px solid;padding-top:1em}.references>div{padding-left:2em;text-indent:-2em}"
    ".notelab-footnotes{font-size:.9em}.notelab-footnotes li{margin:.5em 0}sup{line-height:0}" MEDIA_RULES;
static const char print_css[] =
    "@page{size:A4;margin:22mm 20mm 24mm}body{margin:0;background:white;color:black;font:11pt/1.5 serif}"
    "h1,h2,h3,h4,h5,h6{break-after:avoid;page-break-after:avoid}figure,blockquote,pre{break-inside:avoid}"
    "p{orphans:3;widows:3}a{color:black;text-decoration:underline}hr{border:0;border-top:1px solid black}" MEDIA_RULES;
static const struct { const char *name,*css; } presets[]={
    {"blog",blog_css},{"book",book_css},{"academic",academic_css},{"print",print_css}
};
const char *ce_publish_style_name(CeExportStyle style) {
    return (unsigned)style<=CE_EXPORT_STYLE_PRINT?presets[style].name:NULL;
}
const char *ce_publish_style_css(CeExportStyle style) {
    return (unsigned)style<=CE_EXPORT_STYLE_PRINT?presets[style].css:NULL;
}
static bool fail(char *error,size_t capacity,const char *message) {
    if(error && capacity) snprintf(error,capacity,"%s",message);
    return false;
}
static bool raw_token(const char *css,size_t size,const char *token) {
    size_t n=strlen(token);
    for(size_t i=0;i+n<=size;i++) {
        size_t j=0;
        while(j<n && tolower((unsigned char)css[i+j])==token[j]) j++;
        if(j==n) return true;
    }
    return false;
}
/* Fold ASCII escapes, whitespace and comments for policy checks only. The
 * exporter always writes the original, validated UTF-8 bytes. */
static void fold_css(const char *css,size_t size,char *folded) {
    size_t used=0;
    char quote=0;
    for(size_t i=0;i<size;) {
        unsigned c=(unsigned char)css[i++];
        if(!quote && c=='/' && i<size && css[i]=='*') {
            i++;
            while(i+1<size && !(css[i]=='*' && css[i+1]=='/')) i++;
            i+=2;
            continue;
        }
        bool escaped=c=='\\' && i<size;
        if(escaped) {
            if(css[i]=='\n' || css[i]=='\f' || css[i]=='\r') {
                if(css[i++]=='\r' && i<size && css[i]=='\n') i++;
                continue;
            }
            if(isxdigit((unsigned char)css[i])) {
                c=0;
                for(unsigned n=0;n<6 && i<size && isxdigit((unsigned char)css[i]);n++) {
                    int hex=tolower((unsigned char)css[i++]);
                    c=c*16+(unsigned)(hex<='9'?hex-'0':hex-'a'+10);
                }
                if(i<size && isspace((unsigned char)css[i])) i++;
            } else c=(unsigned char)css[i++];
            /* An escaped quote belongs to the value, never to its delimiters. */
            if(c=='"' || c=='\'') c=127;
        } else if(c=='"' || c=='\'') {
            if(c==(unsigned char)quote) quote=0;
            else if(!quote) quote=(char)c;
        }
        if(c>0 && c<128 && isspace((unsigned char)c)) {
            if(quote && !escaped && (c=='\r' || c=='\n' || c=='\f')) { folded[used++]=quote; quote=0; }
            continue;
        }
        folded[used++]=c>0 && c<128?(char)tolower((unsigned char)c):'\x7f';
    }
    folded[used]=0;
}
static bool remote(const char *url) {
    if(*url=='"' || *url=='\'') url++;
    if(!strncmp(url,"http",4) || !strncmp(url,"//",2) || *url=='\\') return true;
    size_t scheme=strspn(url,"abcdefghijklmnopqrstuvwxyz0123456789+.-");
    return scheme && url[scheme]==':' && strncmp(url,"data:",5);
}
bool ce_publish_style_validate_css(const char *css,size_t size,char *error,size_t capacity) {
    if(error && capacity) *error=0;
    if(!css || size>CE_PUBLISH_CSS_MAX_BYTES || memchr(css,0,size) ||
       ce_csl_unicode_validate(css,size,NULL)!=CE_CSL_UNICODE_OK)
        return fail(error,capacity,"CSS must be UTF-8 without NUL and at most 64 KiB");
    if(raw_token(css,size,"</style") || raw_token(css,size,"<script"))
        return fail(error,capacity,"HTML markup is not allowed in a stylesheet");
    char *folded=malloc(size+1);
    if(!folded) return fail(error,capacity,"Out of memory validating CSS");
    fold_css(css,size,folded);
    bool ok=!strstr(folded,"@import");
    size_t depth=0,resource_depth=0;
    bool variable=false;
    char quote=0;
    for(const char *s=folded;ok && *s;s++) {
        if(quote) { if(*s==quote) quote=0; continue; }
        if(*s=='"' || *s=='\'') { quote=*s; if((resource_depth || variable) && remote(s)) ok=false; }
        else if(*s=='{' || *s==';') variable=!strncmp(s+1,"--",2);
        else if(*s=='}') variable=false;
        else if(*s=='(') {
            depth++;
            size_t pos=(size_t)(s-folded);
            bool resource=(pos>=3 && (!memcmp(s-3,"url",3) || !memcmp(s-3,"src",3))) ||
                          (pos>=9 && !memcmp(s-9,"image-set",9)) || (pos>=5 && !memcmp(s-5,"image",5));
            if(resource) {
                if(!resource_depth) resource_depth=depth;
                if(remote(s+1)) ok=false;
            }
        } else if(*s==')' && depth) {
            if(depth==resource_depth) resource_depth=0;
            depth--;
        }
    }
    free(folded);
    return ok || fail(error,capacity,"CSS imports and remote resources are not allowed");
}
bool ce_publish_style_valid_stem(const char *name,size_t length) {
    char stem[CE_PUBLISH_STYLE_NAME_CAPACITY];
    if(!name || !length || length>=sizeof stem || memchr(name,0,length) || memchr(name,'/',length)) return false;
    memcpy(stem,name,length);
    stem[length]=0;
    return ce_bundle_valid_path(stem);
}

static NoteResult open_styles(const char *root,bool create,NoteStore *styles,char *error,size_t capacity) {
    NoteStore notes={0},writing={0};
    NoteResult result=create?note_store_init(&notes,root):note_store_open_existing(&notes,root);
    if(result==NOTE_OK) result=note_store_open_child(&writing,&notes,".notelab-writing",create);
    if(result==NOTE_OK) result=note_store_open_child(styles,&writing,"styles",create);
    if(result!=NOTE_OK && (create || result!=NOTE_NOT_FOUND))
        fail(error,capacity,*styles->error?styles->error:*writing.error?writing.error:notes.error);
    note_store_destroy(&writing);
    note_store_destroy(&notes);
    return result;
}

static NoteResult collect_style(const char *filename,void *context) {
    CeStyleList *list=context;
    size_t length=strlen(filename)-4; /* The visitor admits only .css files. */
    if(!ce_publish_style_valid_stem(filename,length)) return NOTE_OK;
    char name[CE_PUBLISH_STYLE_NAME_CAPACITY];
    memcpy(name,filename,length);
    name[length]=0;
    size_t pos=0;
    while(pos<list->count && strcmp(list->names[pos],name)<0) ++pos;
    if(pos==CE_PUBLISH_STYLE_LIST_MAX) return NOTE_OK;
    if(!list->names) {
        list->names=malloc(CE_PUBLISH_STYLE_LIST_MAX*sizeof *list->names);
        if(!list->names) return NOTE_NO_MEMORY;
    }
    if(list->count<CE_PUBLISH_STYLE_LIST_MAX) ++list->count;
    memmove(list->names+pos+1,list->names+pos,(list->count-pos-1)*sizeof *list->names);
    memcpy(list->names[pos],name,length+1);
    return NOTE_OK;
}

void ce_publish_style_list_free(CeStyleList *list) {
    if(list) { free(list->names); *list=(CeStyleList){0}; }
}

bool ce_publish_style_list(const char *root,CeStyleList *out,char *error,size_t capacity) {
    if(error && capacity) *error=0;
    if(!out) return fail(error,capacity,"Missing stylesheet list output");
    CeStyleList next={0};
    NoteStore styles={0};
    NoteResult result=open_styles(root,false,&styles,error,capacity);
    if(result==NOTE_OK) {
        result=note_store_visit_css(&styles,collect_style,&next);
        if(result!=NOTE_OK) fail(error,capacity,styles.error);
    } else if(result==NOTE_NOT_FOUND) result=NOTE_OK;
    note_store_destroy(&styles);
    if(result!=NOTE_OK) { ce_publish_style_list_free(&next); return false; }
    ce_publish_style_list_free(out);
    *out=next;
    return true;
}

bool ce_publish_style_load(const char *root,const char *name,char **out,char *error,size_t capacity) {
    if(error && capacity) *error=0;
    if(!out || !name || !ce_publish_style_valid_stem(name,strlen(name)))
        return fail(error,capacity,"Invalid stylesheet name or output");
    char filename[CE_PUBLISH_STYLE_NAME_CAPACITY+4];
    snprintf(filename,sizeof filename,"%s.css",name);
    NoteStore styles={0};
    NoteResult result=open_styles(root,false,&styles,error,capacity);
    char *css=NULL; size_t size=0;
    if(result==NOTE_OK) {
        result=note_store_read_css(&styles,filename,CE_PUBLISH_CSS_MAX_BYTES,&css,&size);
        if(result!=NOTE_OK && result!=NOTE_NOT_FOUND) fail(error,capacity,styles.error);
    }
    bool ok=result==NOTE_NOT_FOUND || (result==NOTE_OK && ce_publish_style_validate_css(css,size,error,capacity));
    note_store_destroy(&styles);
    if(ok) *out=css; else free(css);
    return ok;
}

bool ce_publish_style_save(const char *root,const char *name,const char *css,char *error,size_t capacity) {
    if(!name || !ce_publish_style_valid_stem(name,strlen(name))) return fail(error,capacity,"Invalid stylesheet name");
    size_t size=css?strlen(css):0;
    if(!ce_publish_style_validate_css(css,size,error,capacity)) return false;
    char filename[CE_PUBLISH_STYLE_NAME_CAPACITY+4];
    snprintf(filename,sizeof filename,"%s.css",name);
    NoteStore styles={0};
    NoteResult result=open_styles(root,true,&styles,error,capacity);
    if(result==NOTE_OK) {
        result=note_store_write_css(&styles,filename,css,size);
        if(result!=NOTE_OK) fail(error,capacity,styles.error);
    }
    note_store_destroy(&styles);
    return result==NOTE_OK;
}
