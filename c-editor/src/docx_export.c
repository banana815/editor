#include "docx_export.h"
#include "docx_parts.h"
#include "cJSON.h"
#include <ctype.h>
#include <expat.h>
#include <stdint.h>
#include <stdio.h>

#define WORD_NS "http://schemas.openxmlformats.org/wordprocessingml/2006/main"
#define REL_NS "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
#define PKG_REL "http://schemas.openxmlformats.org/package/2006/relationships"
#define DRAW_NS "http://schemas.openxmlformats.org/drawingml/2006"
#define WORD_MIME "application/vnd.openxmlformats-officedocument.wordprocessingml."
#define REL_ROOT "<Relationships xmlns=\"" PKG_REL "\">"
#define REL_TYPE(id,kind,target) "<Relationship Id=\"" id "\" Type=\"" REL_NS "/" kind "\" Target=\"" target "\"/>"

static const char content_types[] =
    "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
    "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
    "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
    "<Default Extension=\"png\" ContentType=\"image/png\"/><Default Extension=\"jpg\" ContentType=\"image/jpeg\"/>"
    "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/>"
    "<Override PartName=\"/word/document.xml\" ContentType=\"" WORD_MIME "document.main+xml\"/>"
    "<Override PartName=\"/word/styles.xml\" ContentType=\"" WORD_MIME "styles+xml\"/>"
    "<Override PartName=\"/word/numbering.xml\" ContentType=\"" WORD_MIME "numbering+xml\"/></Types>";

static const char package_rels[]=REL_ROOT REL_TYPE("rIdDocument","officeDocument","word/document.xml")
    "<Relationship Id=\"rIdCore\" Type=\"" PKG_REL "/metadata/core-properties\" Target=\"docProps/core.xml\"/></Relationships>";

bool docx_fail(DocxParts *p,const char *reason) {
    if(p->error && p->capacity && !*p->error) snprintf(p->error,p->capacity,"%s",reason);
    return false;
}

bool docx_xml(PublishBuffer *out,const char *text,size_t length) {
    size_t first=0;
    for(size_t i=0;i<length;i++) {
        const char *escape=NULL;
        switch(text[i]) {
            case '&': escape="&amp;"; break;
            case '<': escape="&lt;"; break;
            case '>': escape="&gt;"; break;
            case '"': escape="&quot;"; break;
            case '\r': escape="&#13;"; break;
            case '\n': escape="&#10;"; break;
            case '\t': escape="&#9;"; break;
        }
        if(escape) {
            if(!putn(out,text+first,i-first) || !puts_b(out,escape)) return false;
            first=i+1;
        }
    }
    return putn(out,text+first,length-first);
}

static void number(PublishBuffer *out,size_t value) {
    char buf[32];
    snprintf(buf,sizeof buf,"%zu",value);
    puts_b(out,buf);
}

static bool scheme(const char *url,const char *prefix) {
    while(*prefix) if(tolower((unsigned char)*url++)!=*prefix++) return false;
    return true;
}

bool docx_external_link(DocxParts *p,const char *url,size_t *id) {
    if(!url || !(scheme(url,"https://") || scheme(url,"http://") || scheme(url,"mailto:")))
        return docx_fail(p,"Word 文档只支持网页、邮件和本文章节链接");
    const char *address=strchr(url,':')+1;
    if(!strncmp(address,"//",2)) address+=2;
    if(!*address || strchr("/?#",*address)) return docx_fail(p,"Word 链接缺少目标地址");
    for(const unsigned char *s=(const unsigned char *)url;*s;s++)
        if(*s<=0x20 || *s==0x7f || *s=='\\' || (*s=='%' && (!isxdigit(s[1]) || !isxdigit(s[2]))))
            return docx_fail(p,"Word 链接含无效字符或不完整的百分号编码");
    PublishBuffer *rels=&p->relationships;
    *id=++p->link_count;
    puts_b(rels,"<Relationship Id=\"rIdLink"); number(rels,*id);
    puts_b(rels,"\" Type=\"" REL_NS "/hyperlink\" TargetMode=\"External\" Target=\"");
    docx_xml(rels,url,strlen(url)); puts_b(rels,"\"/>");
    return !rels->failed;
}

static int asset_order(const void *left,const void *right) {
    return strcmp(((const CeBundleEntry *)left)->name,((const CeBundleEntry *)right)->name);
}

bool docx_picture_run(DocxParts *p,const char *src,const char *alt,unsigned width) {
    CeBundleEntry key={.name=src};
    const CeBundleEntry *file=p->asset_count?bsearch(&key,p->assets,p->asset_count,sizeof key,asset_order):NULL;
    if(!file) return docx_fail(p,"找不到 Word 图片的本地资源");
    size_t i=(size_t)(file-p->assets);
    CeImageInfo *info=&p->image_info[i];
    if(!info->width) {
        if(!ce_image_decode(file->data,file->size,info,NULL,p->error,p->capacity)) return false;
        if(strcmp(info->extension,"png") && strcmp(info->extension,"jpg"))
            return docx_fail(p,"Word 图片需要 PNG 或 JPEG");
        if(strcmp(strrchr(file->name,'.')+1,info->extension))
            return docx_fail(p,"Word 图片扩展名与实际内容不符");
        char rel[192];
        snprintf(rel,sizeof rel,"<Relationship Id=\"rIdImage%zu\" Type=\"" REL_NS "/image\" Target=\"media/image%zu.%s\"/>",
                 i+1,i+1,info->extension);
        puts_b(&p->relationships,rel);
    }
    /* Both the page width and height bound a picture. Word expresses extents
     * in EMUs, with 914400 per inch and 9525 per CSS pixel. */
    uint64_t cx=(uint64_t)(width?width:info->width)*9525;
    if(cx>5943600) cx=5943600; /* 6.5 in */
    uint64_t cy=(cx*info->height+info->width/2)/info->width;
    if(cy>8229600) { cy=8229600; cx=(cy*info->width+info->height/2)/info->height; }
    if(!cx) cx=1;
    if(!cy) cy=1;
    char extent[96],picture[96];
    snprintf(extent,sizeof extent," cx=\"%lu\" cy=\"%lu\"",(unsigned long)cx,(unsigned long)cy);
    snprintf(picture,sizeof picture," id=\"%zu\" name=\"Image %zu\"",++p->drawing_count,i+1);
    PublishBuffer *b=&p->body;
    puts_b(b,"<w:r><w:drawing><wp:inline><wp:extent"); puts_b(b,extent);
    puts_b(b,"/><wp:docPr"); puts_b(b,picture); puts_b(b," descr=\""); docx_xml(b,alt,strlen(alt)); puts_b(b,"\"/>");
    puts_b(b,"<wp:cNvGraphicFramePr><a:graphicFrameLocks noChangeAspect=\"1\"/></wp:cNvGraphicFramePr>"
        "<a:graphic><a:graphicData uri=\"" DRAW_NS "/picture\"><pic:pic><pic:nvPicPr><pic:cNvPr");
    puts_b(b,picture); puts_b(b,"/><pic:cNvPicPr/></pic:nvPicPr><pic:blipFill><a:blip r:embed=\"rIdImage");
    number(b,i+1); puts_b(b,"\"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>"
        "<pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext"); puts_b(b,extent);
    puts_b(b,"/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr></pic:pic>"
        "</a:graphicData></a:graphic></wp:inline></w:drawing></w:r>");
    return !b->failed && !p->relationships.failed;
}

/* Mark only the position of a citation in the publishing tree. Word renders
 * the typed output of the fresh processor snapshot when it reaches this node. */
static char *citation_marker(void *state,const cJSON *node,char *error,size_t capacity) {
    DocxParts *p=state;
    if(!p->snapshot) { docx_fail(p,"导出 Word 引用需要重新生成的文献来源"); return NULL; }
    const cJSON *attrs=cJSON_GetObjectItemCaseSensitive(node,"attrs");
    const char *type=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(node,"type"));
    PublishBuffer marker={0};
    if(type && !strcmp(type,"zoteroCitationBlock")) {
        const char *id=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(attrs,"citationId"));
        if(!id || !*id) { docx_fail(p,"引文缺少标识"); return NULL; }
        puts_b(&marker,"<nl-citation id=\""); docx_xml(&marker,id,strlen(id)); puts_b(&marker,"\"/>");
        const char *note=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(attrs,"note"));
        if(note && *note) {
            puts_b(&marker,"<blockquote><p>");
            while(*note) {
                size_t n=strcspn(note,"\r\n");
                docx_xml(&marker,note,n); note+=n;
                if(*note) {
                    if(*note++=='\r' && *note=='\n') note++;
                    puts_b(&marker,"<br/>");
                }
            }
            puts_b(&marker,"</p></blockquote>");
        }
    } else if(type && !strcmp(type,"zoteroEndnoteSection")) puts_b(&marker,"<nl-bibliography/>");
    else { docx_fail(p,"无法导出未知引用块"); return NULL; }
    if(!marker.failed) return marker.data;
    free(marker.data); (void)error; (void)capacity;
    docx_fail(p,"Word 引用超出可用空间"); return NULL;
}

static CeBundleEntry text_part(const char *path,const char *xml) {
    return (CeBundleEntry){path,(const unsigned char *)xml,strlen(xml)};
}

static bool well_formed(const CeBundleEntry *part) {
    XML_Parser parser=XML_ParserCreateNS("UTF-8",'|');
    if(!parser) return false;
    bool ok=XML_Parse(parser,(const char *)part->data,(int)part->size,XML_TRUE)==XML_STATUS_OK;
    XML_ParserFree(parser);
    return ok;
}

static bool package(DocxParts *p,const char *title,unsigned char **out,size_t *size) {
    PublishBuffer core={0},doc={0},rels={0},numbering={0};
    puts_b(&core,"<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\""
                 " xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>");
    docx_xml(&core,title,strlen(title));
    puts_b(&core,"</dc:title></cp:coreProperties>");
    puts_b(&doc,"<w:document xmlns:w=\"" WORD_NS "\" xmlns:r=\"" REL_NS "\" xmlns:a=\"" DRAW_NS "/main\""
        " xmlns:wp=\"" DRAW_NS "/wordprocessingDrawing\" xmlns:pic=\"" DRAW_NS "/picture\"><w:body>");
    if(p->body.size) putn(&doc,p->body.data,p->body.size);
    else puts_b(&doc,"<w:p/>");
    puts_b(&doc,"<w:sectPr><w:pgSz w:w=\"12240\" w:h=\"15840\"/>"
        "<w:pgMar w:top=\"1440\" w:right=\"1440\" w:bottom=\"1440\" w:left=\"1440\""
        " w:header=\"720\" w:footer=\"720\" w:gutter=\"0\"/></w:sectPr></w:body></w:document>");
    puts_b(&rels,REL_ROOT REL_TYPE("rIdStyles","styles","styles.xml") REL_TYPE("rIdNumbering","numbering","numbering.xml"));
    if(p->relationships.size) putn(&rels,p->relationships.data,p->relationships.size);
    puts_b(&rels,"</Relationships>");
    puts_b(&numbering,"<w:numbering xmlns:w=\"" WORD_NS "\">");
    if(p->abstract_nums.size) putn(&numbering,p->abstract_nums.data,p->abstract_nums.size);
    if(p->nums.size) putn(&numbering,p->nums.data,p->nums.size);
    puts_b(&numbering,"</w:numbering>");
    bool ok=!core.failed && !doc.failed && !rels.failed && !numbering.failed && !p->body.failed &&
        !p->abstract_nums.failed && !p->nums.failed && !p->relationships.failed;
    const size_t required=7;
    CeBundleEntry *entries=calloc(required+p->asset_count,sizeof *entries);
    char (*paths)[48]=calloc(p->asset_count?p->asset_count:1,sizeof *paths);
    if(!ok || !entries || !paths) ok=docx_fail(p,"Word 文档超出可用空间");
    if(ok) {
        entries[0]=text_part("[Content_Types].xml",content_types);
        entries[1]=text_part("_rels/.rels",package_rels);
        entries[2]=text_part("docProps/core.xml",core.data);
        entries[3]=text_part("word/document.xml",doc.data);
        entries[4]=text_part("word/styles.xml",docx_styles_xml());
        entries[5]=text_part("word/numbering.xml",numbering.data);
        entries[6]=text_part("word/_rels/document.xml.rels",rels.data);
        for(size_t i=0;ok && i<required;i++)
            if(!well_formed(&entries[i])) ok=docx_fail(p,"文稿或引文含有 Word XML 无法表示的字符或格式");
    }
    for(size_t i=0;ok && i<p->asset_count;i++) {
        if(!p->image_info[i].width) { ok=docx_fail(p,"Word 图片未能关联到正文"); break; }
        snprintf(paths[i],sizeof paths[i],"word/media/image%zu.%s",i+1,p->image_info[i].extension);
        entries[required+i]=(CeBundleEntry){paths[i],p->assets[i].data,p->assets[i].size};
    }
    if(ok) ok=ce_bundle_write(entries,required+p->asset_count,out,size,p->error,p->capacity);
    free(paths); free(entries); free(numbering.data); free(rels.data); free(doc.data); free(core.data);
    return ok;
}

bool ce_docx_export(const CeDocument *doc,const CeCitationPrepared *snapshot,const char *title,
                    CeImageStore *images,CePublishPng to_png,unsigned char **out,size_t *size,
                    char *error,size_t capacity) {
    DocxParts parts={.snapshot=snapshot,.error=error,.capacity=capacity};
    if(error && capacity) *error=0;
    if(!doc || !out || !size || !title || !*title) return docx_fail(&parts,"Word 导出缺少文章或标题");
    CeBundle assets={0};
    char *body=ce_image_publish_resources(doc,CE_PUBLISH_XHTML,citation_marker,&parts,images,to_png,
                                          &assets,error,capacity);
    bool ok=body!=NULL;
    if(ok && assets.count>CE_BUNDLE_MAX_ENTRIES-7) ok=docx_fail(&parts,"Word 图片数量超出上限");
    if(ok && assets.count) {
        qsort(assets.entries,assets.count,sizeof *assets.entries,asset_order);
        parts.assets=assets.entries; parts.asset_count=assets.count;
        parts.image_info=calloc(assets.count,sizeof *parts.image_info);
        if(!parts.image_info) ok=docx_fail(&parts,"内存不足，无法导出 Word 图片");
    }
    if(ok) ok=docx_convert_xhtml(&parts,body) && package(&parts,title,out,size);
    if(!ok) docx_fail(&parts,"无法生成完整的 Word 文档");
    free(parts.image_info); free(parts.body.data); free(parts.abstract_nums.data); free(parts.nums.data);
    free(parts.relationships.data); free(body); ce_bundle_free(&assets);
    return ok;
}
