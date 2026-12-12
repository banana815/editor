#include "publish_epub.h"
#include "bundle_archive.h"
#include "citation_digest.h"
#include "csl_xml.h"
#include "image_fixtures.h"
#include "fault_alloc.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

static char error[512];
static const CeBundleEntry *entry(const CeBundle *book,const char *path) {
    for(size_t i=0;i<book->count;i++) if(!strcmp(book->entries[i].name,path)) return &book->entries[i];
    assert(!"Missing EPUB entry"); return NULL;
}
static char *text_file(const CeBundle *book,const char *path) {
    const CeBundleEntry *file=entry(book,path);
    char *s=malloc(file->size+1); assert(s);
    memcpy(s,file->data,file->size); s[file->size]=0;
    return s;
}
static CeDocument *document(const char *source,CeFormat format) {
    CeDocument *doc=ce_document_new();
    assert(doc && ce_document_import(doc,source,format,error,sizeof error));
    return doc;
}
static void write_style_file(const char *path,const char *bytes,size_t size) {
#ifdef _MSC_VER
    FILE *f=NULL;
    assert(fopen_s(&f,path,"wb")==0);
#else
    FILE *f=fopen(path,"wb");
#endif
    assert(f && fwrite(bytes,1,size,f)==size && !fclose(f));
}
static void style_files(const char *root) {
    const char *names[]={"blog","book","academic","print"};
    const char *signatures[]={"max-width:768px","text-indent:2em",".references","@page"};
    for(int i=0;i<4;i++) {
        const char *css=ce_publish_style_css((CeExportStyle)i);
        assert(!strcmp(names[i],ce_publish_style_name((CeExportStyle)i)) && strstr(css,signatures[i]));
        assert(ce_publish_style_validate_css(css,strlen(css),error,sizeof error));
        char *page=ce_document_publish_html_page_styled("<p>ok</p>","A & \"B\" <C>",(CeExportStyle)i,"p{color:navy}");
        assert(page && strstr(page,"<title>A &amp; &quot;B&quot; &lt;C&gt;</title>") && strstr(page,css) &&
               strstr(page,"\np{color:navy}</style>") && strstr(page,"<body>\n<p>ok</p>"));
        free(page);
    }
    char *legacy=ce_document_publish_html_page("body"),*blog=ce_document_publish_html_page_styled("body",NULL,CE_EXPORT_STYLE_BLOG,NULL);
    assert(legacy && blog && !strcmp(legacy,blog) && !strstr(legacy,"<title>"));
    assert(strstr(legacy,"<meta charset=\"utf-8\">") &&
           strstr(legacy,ce_publish_style_css(CE_EXPORT_STYLE_BLOG)) &&
           strstr(legacy,".task-list{list-style:none}") &&
           strstr(legacy,"<body>\nbody</body></html>\n"));
    free(legacy); free(blog);
    const char *bad[]={"a{}</StYle>","/* <SCRIPT */","@ImPorT 'x.css';","a{src:UrL( 'HTTPS://example.invalid/a')}",
        "a{src:url(//example.invalid/a)}","@\\69mport 'x.css';","a{src:u\\72l(h\\74tp://example.invalid)}",
        "a{background:image-set(\"//example.invalid/x\" 1x)}", "p::after{content:\"\\\"\"}a{src:url(https://example.invalid)}",
        "a{--asset:'//example.invalid/x';background:image-set(var(--asset))}"};
    for(size_t i=0;i<sizeof bad/sizeof *bad;i++) {
        assert(!ce_publish_style_validate_css(bad[i],strlen(bad[i]),error,sizeof error) && *error);
        assert(!ce_document_publish_html_page_styled("body",NULL,CE_EXPORT_STYLE_BOOK,bad[i]));
    }
    assert(!ce_publish_style_validate_css("x\0y",3,error,sizeof error));
    assert(!ce_publish_style_validate_css("\xff",1,error,sizeof error));
    char *large=malloc(CE_PUBLISH_CSS_MAX_BYTES+2); assert(large);
    memset(large,' ',CE_PUBLISH_CSS_MAX_BYTES+1);
    large[CE_PUBLISH_CSS_MAX_BYTES+1]=0;
    assert(ce_publish_style_validate_css(large,CE_PUBLISH_CSS_MAX_BYTES,error,sizeof error));
    assert(!ce_publish_style_validate_css(large,CE_PUBLISH_CSS_MAX_BYTES+1,error,sizeof error));
    char path[2048];
    CeStyleList list={0};
    assert(ce_publish_style_list(root,&list,error,sizeof error) && !list.count && !list.names);
    char *css=(char *)"unchanged";
    assert(ce_publish_style_load(root,"absent-style",&css,error,sizeof error) && !css);
    const char *invalid[]={"","../outside","sub/name","sub\\name","CON","..","bad:stem","trail.","trail "};
    for(size_t i=0;i<sizeof invalid/sizeof *invalid;i++) {
        assert(!ce_publish_style_save(root,invalid[i],"p{}",error,sizeof error) && *error);
        assert(!ce_publish_style_load(root,invalid[i],&css,error,sizeof error) && *error && !css);
    }
    assert(!ce_publish_style_save(root,"book",large,error,sizeof error));
    NoteStore dir={0};
    assert(note_store_open_existing(&dir,root)==NOTE_NOT_FOUND); /* Reads and rejected saves create nothing. */
    large[CE_PUBLISH_CSS_MAX_BYTES]=0;
    assert(ce_publish_style_save(root,"book",large,error,sizeof error));
    assert(ce_publish_style_load(root,"book",&css,error,sizeof error) && !strcmp(css,large));
    free(css); css=NULL;
    large[CE_PUBLISH_CSS_MAX_BYTES]=' ';
    snprintf(path,sizeof path,"%s/.notelab-writing/styles/book.css",root);
    write_style_file(path,large,CE_PUBLISH_CSS_MAX_BYTES+1);
    assert(!ce_publish_style_load(root,"book",&css,error,sizeof error) && *error && !css);
    write_style_file(path,"a\0b",3);
    assert(!ce_publish_style_load(root,"book",&css,error,sizeof error) && *error);
    assert(ce_publish_style_save(root,"book","p{color:navy}",error,sizeof error));
    for(size_t i=0;i<sizeof bad/sizeof *bad;i++) assert(!ce_publish_style_save(root,"book",bad[i],error,sizeof error) && *error);
    assert(ce_publish_style_load(root,"book",&css,error,sizeof error) && !strcmp(css,"p{color:navy}"));
    char *page=ce_document_publish_html_page_styled("<p>ok</p>","Book",CE_EXPORT_STYLE_PRINT,css);
    assert(page && strstr(page,"@page") && strstr(page,"\np{color:navy}</style>"));
    free(page);
    free(css); free(large);

    assert(ce_publish_style_save(root,"book-2","",error,sizeof error));
    assert(ce_publish_style_save(root,"书稿","p{}",error,sizeof error));
    snprintf(path,sizeof path,"%s/.notelab-writing/styles/ignored.css",root);
    assert(note_store_init(&dir,path)==NOTE_OK); note_store_destroy(&dir);
    snprintf(path,sizeof path,"%s/.notelab-writing/styles/info.txt",root);
    write_style_file(path,"x",1);
    snprintf(path,sizeof path,"%s/.notelab-writing/styles/.css",root);
    write_style_file(path,"p{}",3);
    assert(ce_publish_style_list(root,&list,error,sizeof error) && list.count==3);
    assert(!strcmp(list.names[0],"book") && !strcmp(list.names[1],"book-2") && !strcmp(list.names[2],"书稿"));
    for(int i=65;i>=0;i--) {
        char stem[16]; snprintf(stem,sizeof stem,"s%02d",i);
        assert(ce_publish_style_save(root,stem,"",error,sizeof error));
    }
    assert(ce_publish_style_list(root,&list,error,sizeof error) && list.count==64);
    assert(!strcmp(list.names[0],"book") && !strcmp(list.names[63],"s61"));
    for(size_t i=1;i<list.count;i++) assert(strcmp(list.names[i-1],list.names[i])<0);
    assert(!ce_publish_style_list(path,&list,error,sizeof error) && *error && list.count==64);
    ce_publish_style_list_free(&list);
    assert(!list.count && !list.names);
}
typedef struct { unsigned calls; const char *html; } Atom;
static char *atom_html(void *context,const struct cJSON *atom,char *diagnostic,size_t capacity) {
    Atom *state=context; assert(atom); (void)diagnostic; (void)capacity;
    ++state->calls; size_t n=strlen(state->html)+1;
    char *s=malloc(n); if(s) memcpy(s,state->html,n);
    return s;
}
static CeBundle make_book(const CePublishEpubChapter *chapters,size_t count,const CeEpubOptions *options,Atom *atom,CeImageStore *images) {
    unsigned char *bytes=NULL; size_t size=0;
    if(!ce_publish_epub(chapters,count,options,atom?atom_html:NULL,atom,images,&bytes,&size,error,sizeof error))
        fprintf(stderr,"EPUB: %s\n",error);
    assert(bytes && size>58 && !memcmp(bytes,"PK\x03\x04",4));
    /* Physical local header, compression, length, name length, and extra field. */
    assert(bytes[8]==0 && bytes[9]==0 && bytes[18]==20 && bytes[22]==20 && bytes[26]==8 && !bytes[27] && !bytes[28] && !bytes[29]);
    assert(!memcmp(bytes+30,"mimetypeapplication/epub+zip",28));
    CeBundle book={0}; assert(ce_bundle_read(bytes,size,&book,error,sizeof error)); free(bytes);
    assert(!strcmp(book.entries[0].name,"mimetype") && book.entries[0].size==20 &&
           !memcmp(book.entries[0].data,"application/epub+zip",20));
    for(size_t i=0;i<book.count;i++) {
        const CeBundleEntry *file=&book.entries[i];
        const char *ext=strrchr(file->name,'.');
        if(!ext || (strcmp(ext,".xml") && strcmp(ext,".opf") && strcmp(ext,".xhtml"))) continue;
        CeCslXml *xml=ce_csl_xml_parse((const char *)file->data,file->size,error,sizeof error);
        assert(xml && xml->root);
        if(!strcmp(ext,".xhtml")) assert(!strcmp(xml->root->name,"http://www.w3.org/1999/xhtml\x1fhtml"));
        ce_csl_xml_free(xml);
    }
    return book;
}
static void reject(const CePublishEpubChapter *chapters,size_t count,const CeEpubOptions *options,Atom *atom,CeImageStore *images) {
    unsigned char sentinel,*out=&sentinel; size_t size=123;
    assert(!ce_publish_epub(chapters,count,options,atom?atom_html:NULL,atom,images,&out,&size,error,sizeof error));
    assert(*error && out==&sentinel && size==123);
}
static void json_allocation_failures(const CePublishEpubChapter *chapters,const CeEpubOptions *options,
                                     Atom *atom,CeImageStore *store) {
    unsigned char *out=NULL;
    size_t size=0;
    fault_install_json_hooks();
    fault_begin(0);
    assert(ce_publish_epub(chapters,3,options,atom_html,atom,store,&out,&size,error,sizeof error));
    size_t calls=fault_end();
    free(out);
    assert(calls && !fault_live && !fault_bytes);
    for(size_t point=1;point<=calls;point++) {
        fault_begin(point);
        reject(chapters,3,options,atom,store);
        fault_end();
        assert(!fault_live && !fault_bytes);
    }
    cJSON_InitHooks(NULL);
    printf("EPUB retained outputs at %zu persistent JSON allocation failures\n",calls);
}
#if defined(_MSC_VER) && defined(_DEBUG)
static void style_allocation_failures(const char *root) {
    size_t total=0;
    for(size_t point=0;point<=total;point++) {
        char sentinel,*css=&sentinel;
        _CrtMemState before; _CrtMemCheckpoint(&before);
        crt_fault_begin(point);
        bool ok=ce_publish_style_load(root,"book",&css,error,sizeof error);
        size_t calls=crt_fault_end();
        if(!point) { assert(ok && calls); total=calls; }
        if(ok) { assert(css && css!=&sentinel && !strcmp(css,"p{color:navy}")); free(css); }
        else assert(css==&sentinel && *error);
        crt_check_released(&before,"Stylesheet load",point);
    }
    printf("Debug CRT swept %zu stylesheet allocations\n",total);
    char workspace[2048];
    snprintf(workspace,sizeof workspace,"%s/style-faults",root);
    for(int save=0;save<=1;save++) {
        total=0;
        for(size_t point=0;point<=total;point++) {
            assert(ce_publish_style_save(workspace,"proof","p{color:navy}",error,sizeof error));
            _CrtMemState before; _CrtMemCheckpoint(&before);
            CeStyleList list={0};
            assert(ce_publish_style_list(workspace,&list,error,sizeof error) && list.count==1);
            void *previous=list.names;
            crt_fault_begin(point);
            bool ok=save?ce_publish_style_save(workspace,"proof","p{color:olive}",error,sizeof error):
                         ce_publish_style_list(workspace,&list,error,sizeof error);
            size_t calls=crt_fault_end();
            if(!point) { assert(ok && calls); total=calls; }
            if(!ok) assert(*error && list.names==previous);
            assert(list.count==1 && !strcmp(list.names[0],"proof"));
            ce_publish_style_list_free(&list);
            char *css=NULL;
            assert(ce_publish_style_load(workspace,"proof",&css,error,sizeof error) && css);
            assert(!strcmp(css,save && ok?"p{color:olive}":"p{color:navy}")); free(css);
            crt_check_released(&before,save?"Stylesheet save":"Stylesheet list",point);
        }
        printf("Debug CRT swept %zu stylesheet %s allocations\n",total,save?"save":"list");
    }
}
static void same_book(const CeBundle *expected,const unsigned char *bytes,size_t size) {
    CeBundle actual={0};
    assert(ce_bundle_read(bytes,size,&actual,error,sizeof error) && actual.count==expected->count);
    for(size_t i=0;i<actual.count;i++) {
        const CeBundleEntry *a=&actual.entries[i],*b=&expected->entries[i];
        assert(!strcmp(a->name,b->name) && a->size==b->size);
        if(strcmp(a->name,"OEBPS/content.opf")) assert(!memcmp(a->data,b->data,a->size));
        else {
            /* The modification timestamp can advance while the sweep runs. */
            const char tag[]="<meta property=\"dcterms:modified\">";
            char *opf=text_file(expected,b->name),*start=strstr(opf,tag);
            assert(start);
            size_t at=(size_t)(start-opf)+sizeof tag-1;
            assert(at+20<a->size && !memcmp(a->data,b->data,at));
            for(size_t j=at;j<at+20;j++) {
                if(b->data[j]>='0' && b->data[j]<='9') assert(a->data[j]>='0' && a->data[j]<='9');
                else assert(a->data[j]==b->data[j]);
            }
            assert(!memcmp(a->data+at+20,b->data+at+20,a->size-at-20));
            free(opf);
        }
    }
    ce_bundle_free(&actual);
}
/* Exercise the linked publisher (including cJSON, Expat, image decoding and
 * ZIP assembly) with each Debug CRT allocation failing once in turn. */
static void allocation_failures(const CePublishEpubChapter *chapters,const CeEpubOptions *options,Atom *atom,CeImageStore *store) {
    CeBundle expected=make_book(chapters,3,options,atom,store);
    size_t total=0;
    for(size_t attempt=0;attempt<=total;attempt++) {
        unsigned char sentinel,*out=&sentinel; size_t size=123;
        _CrtMemState before;
        _CrtMemCheckpoint(&before);
        crt_fault_begin(attempt);
        bool ok=ce_publish_epub(chapters,3,options,atom_html,atom,store,&out,&size,error,sizeof error);
        size_t allocations=crt_fault_end();
        if(!attempt) { assert(ok && allocations); total=allocations; }
        if(ok) { assert(out!=&sentinel); same_book(&expected,out,size); free(out); }
        else assert(*error && out==&sentinel && size==123);
        crt_check_released(&before,"EPUB",attempt);
    }
    ce_bundle_free(&expected); printf("Debug CRT swept %zu EPUB allocations\n",total);
}
#endif
static void chapters_and_images(const char *root) {
    CeImageStore store={0}; assert(ce_image_store_open(&store,root));
    char png[83],bmp[83],jpeg[83];
    assert(ce_image_store_add(&store,image_png,sizeof image_png,png,NULL));
    assert(ce_image_store_add(&store,image_bmp,sizeof image_bmp,bmp,NULL));
    assert(ce_image_store_add(&store,image_jpeg,sizeof image_jpeg,jpeg,NULL));
    const char *head="{\"type\":\"doc\",\"content\":[";
    const char *picture="{\"type\":\"image\",\"attrs\":{\"src\":\"%s\",\"alt\":\"a\\nb & <c>\",\"caption\":\"caption\"}}";
    char image[384],extra[384],photo[384],json[3072];
    snprintf(image,sizeof image,picture,png); snprintf(extra,sizeof extra,picture,bmp); snprintf(photo,sizeof photo,picture,jpeg);
    snprintf(json,sizeof json,"%s%s,{\"type\":\"zoteroCitationBlock\",\"attrs\":{\"citationId\":\"c\",\"cslRenderJson\":\"POISON\"}}]}",head,image);
    CeDocument *illustrated=document(json,CE_FORMAT_JSON);
    CeDocument *article=document("<h1>Part <em>A &amp; B</em></h1><h2>中文</h2><h2>中文</h2><h3>Detail</h3>"
        "<p><span data-notelab-comment=\"1\">DRAFT SECRET</span>"
        "<span data-notelab-footnote=\"Source &amp; note\">anchor</span><br>Next</p><hr>",CE_FORMAT_HTML);
    snprintf(json,sizeof json,"%s%s,%s,%s]}",head,image,extra,photo);
    CeDocument *gallery=document(json,CE_FORMAT_JSON);
    CePublishEpubChapter chapters[]={{"One & <Two>",article},{"Two",illustrated},{NULL,gallery}};
    Atom atom={0,"<div class=\"citation\">FRESH<br>line&nbsp;2</div>"};
    char *before=ce_document_export_json(article);
    CeBundle book=make_book(chapters,1,NULL,NULL,NULL);
    assert(book.count==6);
    char *opf=text_file(&book,"OEBPS/content.opf"),*css=text_file(&book,"OEBPS/style.css"),*container=text_file(&book,"META-INF/container.xml");
    assert(strstr(opf,"<dc:title>Note Lab</dc:title>") && strstr(opf,"<dc:language>zh-CN</dc:language>") && !strstr(opf,"<dc:creator>"));
    assert(!strcmp(css,ce_publish_style_css(CE_EXPORT_STYLE_BLOG)) && strstr(container,"full-path=\"OEBPS/content.opf\""));
    free(opf); free(css); free(container); ce_bundle_free(&book);
    char *custom=NULL;
    assert(ce_publish_style_load(root,"book",&custom,error,sizeof error) && custom);
    CeEpubOptions options={"书 <&\"","Author & Editor","zh-Hant-TW",CE_EXPORT_STYLE_ACADEMIC,custom};
    book=make_book(chapters,3,&options,&atom,&store);
    assert(book.count==11 && atom.calls==1);
    opf=text_file(&book,"OEBPS/content.opf"); css=text_file(&book,"OEBPS/style.css");
    assert(strstr(css,ce_publish_style_css(options.style)) && strstr(css,"\np{color:navy}"));
    assert(strstr(opf,"书 &lt;&amp;&quot;") && strstr(opf,"Author &amp; Editor") && strstr(opf,"zh-Hant-TW") &&
           strstr(opf,"property=\"dcterms:modified\"") && strstr(opf,"properties=\"nav\"") && strstr(opf,"properties=\"cover-image\""));
    assert(strstr(opf,"<itemref idref=\"ch-1\"/>\n<itemref idref=\"ch-2\"/>\n<itemref idref=\"ch-3\"/>"));
    char *nav=text_file(&book,"OEBPS/nav.xhtml"),*one=text_file(&book,"OEBPS/chapter-001.xhtml"),*two=text_file(&book,"OEBPS/chapter-002.xhtml");
    assert(strstr(nav,"epub:type=\"toc\"") && strstr(nav,"chapter-001.xhtml#heading-1\">Part A &amp; B</a><ol>") &&
           strstr(nav,"chapter-001.xhtml#heading-2\">中文") && strstr(nav,"chapter-001.xhtml#heading-3\">中文") &&
           !strstr(nav,"Detail") && strstr(nav,"chapter-003.xhtml\">第 3 章"));
    assert(strstr(one,"id=\"heading-1\"") && strstr(one,"id=\"heading-3\"") && strstr(one,"<br/>") && strstr(one,"<hr/>") &&
           strstr(one,"href=\"#fn-1\">[1]") && strstr(one,"id=\"fn-1\">Source &amp; note") && !strstr(one,"DRAFT SECRET"));
    assert(strstr(two,"FRESH<br/>line&#160;2") && !strstr(two,"POISON") && strstr(two,"alt=\"a\nb &amp; &lt;c&gt;\"") &&
           strstr(two,"height:auto\"/>") && !strstr(two,"notelab-asset:") && strstr(two,ce_image_asset_name(png)));
    char path[96]; snprintf(path,sizeof path,"OEBPS/assets/%s",ce_image_asset_name(png));
    const CeBundleEntry *file=entry(&book,path);
    assert(file->size==sizeof image_png && !memcmp(file->data,image_png,file->size) && strstr(opf,path+6));
    const CeBundleEntry *converted=NULL;
    for(size_t i=0;i<book.count;i++)
        if(strstr(book.entries[i].name,".png") && strcmp(book.entries[i].name,path)) converted=&book.entries[i];
    assert(converted);
    file=converted;
    CeCitationDigest digest; char hex[65]; ce_citation_digest_init(&digest);
    assert(ce_citation_digest_update(&digest,file->data,file->size,NULL,0) && ce_citation_digest_final_hex(&digest,hex,NULL,0));
    snprintf(path,sizeof path,"OEBPS/assets/%s.png",hex); assert(!strcmp(path,file->name));
    unsigned char *pixels=NULL; CeImageInfo info;
    assert(ce_image_decode(file->data,file->size,&info,&pixels,error,sizeof error) && !strcmp(info.extension,"png") &&
           info.width==2 && info.height==1 && !memcmp(pixels,"\xff\0\0\xff\0\xff\0\xff",8)); free(pixels);
    snprintf(path,sizeof path,"OEBPS/assets/%s",ce_image_asset_name(jpeg)); file=entry(&book,path);
    assert(file->size==sizeof image_jpeg && !memcmp(file->data,image_jpeg,file->size) && strstr(opf,"image/jpeg"));
    free(opf); free(css); free(nav); free(one); free(two); ce_bundle_free(&book);
    json_allocation_failures(chapters,&options,&atom,&store);
#if defined(_MSC_VER) && defined(_DEBUG)
    allocation_failures(chapters,&options,&atom,&store);
#endif

    reject(chapters,0,NULL,NULL,NULL); reject(chapters,10000,NULL,NULL,NULL);
    reject(NULL,1,NULL,NULL,NULL); reject(chapters,3,&options,&atom,NULL);
    free(custom);
    options.custom_css="@import 'invalid';"; reject(chapters,1,&options,NULL,NULL); options.custom_css=NULL;
    options.language="en-u"; reject(chapters,1,&options,NULL,NULL); options.language="en";
    options.author="\x01"; reject(chapters,1,&options,NULL,NULL);
    options.author=NULL; options.title="\xc0\xaf"; reject(chapters,1,&options,NULL,NULL);
    atom.html="<b>broken</i>"; reject(chapters+1,1,NULL,&atom,&store);
    atom.html="<i>\xff</i>"; reject(chapters+1,1,NULL,&atom,&store);
    reject(chapters+1,1,NULL,NULL,&store);
    char *after=ce_document_export_json(article); assert(before && after && !strcmp(before,after)); free(before); free(after);
    chapters[0].doc=NULL; reject(chapters,1,NULL,NULL,NULL);
    assert(ce_document_import(article,"<p><span data-notelab-comment=\"1\">hidden</span></p>",CE_FORMAT_HTML,error,sizeof error));
    chapters[0].doc=article; reject(chapters,1,NULL,NULL,NULL);
    assert(ce_document_import(article,"  ",CE_FORMAT_TEXT,error,sizeof error)); reject(chapters,1,NULL,NULL,NULL);
    png[14]=png[14]=='a'?'b':'a'; snprintf(image,sizeof image,picture,png); snprintf(json,sizeof json,"%s%s]}",head,image);
    assert(ce_document_import(article,json,CE_FORMAT_JSON,error,sizeof error)); reject(chapters,1,NULL,NULL,&store);
    ce_document_free(illustrated); ce_document_free(article); ce_document_free(gallery); ce_image_store_close(&store);
}
int main(int argc,char **argv) {
#if defined(_MSC_VER) && defined(_DEBUG)
    _set_error_mode(_OUT_TO_STDERR); _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE); _CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
#endif
    assert(argc==2);
    char root[1536];
#ifdef _WIN32
    int pid=_getpid();
#else
    int pid=(int)getpid();
#endif
    snprintf(root,sizeof root,"%s/run-%d-%lld",argv[1],pid,(long long)time(NULL));
    style_files(root);
#if defined(_MSC_VER) && defined(_DEBUG)
    style_allocation_failures(root);
#endif
    chapters_and_images(root);
    puts("EPUB styles, XML, navigation, spine, annotations, citations, images and atomic failure paths passed");
    return 0;
}
