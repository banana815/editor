/* The fixed profiles cover real manuscript output. Direct typed runs exercise
 * formats and link combinations that those particular styles do not emit. */
#include "../src/docx_csl.c"
#include <assert.h>
#include <expat.h>

static char error[256];
static const char item[]="{\"id\":\"a\",\"type\":\"book\",\"title\":\"研究 & <i>Writing</i>\","
    "\"author\":[{\"family\":\"Lin\",\"given\":\"Jane\"}],\"issued\":{\"date-parts\":[[2020]]},\"publisher\":\"出版社\"}";

static CeDocument *manuscript(void) {
    cJSON *root=cJSON_Parse("{\"type\":\"doc\",\"content\":[{\"type\":\"zoteroCitationBlock\",\"attrs\":"
        "{\"citationId\":\"c1\",\"sourceId\":\"a\",\"itemUri\":\"https://items.example/a\","
        "\"title\":\"stale title\",\"cslRenderJson\":\"stale cache\"}}]}");
    assert(root);
    cJSON *atom=cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(root,"content"),0);
    assert(cJSON_AddStringToObject(cJSON_GetObjectItemCaseSensitive(atom,"attrs"),"cslJson",item));
    char *json=cJSON_PrintUnformatted(root);
    CeDocument *doc=ce_document_new();
    assert(json && doc && ce_document_import(doc,json,CE_FORMAT_JSON,error,sizeof error));
    cJSON_Delete(root);
    cJSON_free(json);
    return doc;
}

static void check_xml(const char *xml) {
    XML_Parser parser=XML_ParserCreateNS(NULL,'|');
    assert(parser && XML_Parse(parser,xml,(int)strlen(xml),1)==XML_STATUS_OK);
    XML_ParserFree(parser);
}

static void profile(CeDocument *doc,CeCitationProfile which) {
    CeCitationStyle *style=NULL;
    CeCitationPrepared *snapshot=NULL;
    assert(ce_citation_style_load(which,NULL,NULL,&style,error,sizeof error));
    assert(ce_citations_prepare(doc,style,NULL,NULL,&snapshot,error,sizeof error));
    DocxParts p={.snapshot=snapshot,.error=error,.capacity=sizeof error};
    assert(puts_b(&p.body,"<w:body xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
                          "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"));
    assert(docx_csl(&p,"c1") && docx_csl(&p,NULL));
    assert(puts_b(&p.body,"</w:body>"));
    check_xml(p.body.data);
    assert(strstr(p.body.data,"研究") && strstr(p.body.data,"&amp;") && strstr(p.body.data,"出版社"));
    assert(!strstr(p.body.data,"stale") && !strstr(p.body.data,"cslRenderJson"));
    if(which==CE_CITATION_PROFILE_APA) {
        assert(strstr(p.body.data,"Lin") && strstr(p.body.data,"2020") && strstr(p.body.data,"<w:i/>"));
        assert(strstr(p.body.data,"w:hanging=\"720\"") && strstr(p.body.data,"w:line=\"480\""));
        assert(!strstr(p.body.data,"<w:tbl>"));
    } else {
        assert(strstr(p.body.data,"<w:tblGrid>") && strstr(p.body.data,"</w:tc><w:tc>"));
        assert(strstr(p.body.data,"w:line=\"240\""));
        if(which==CE_CITATION_PROFILE_GBT) assert(strstr(p.body.data,"w:val=\"superscript\""));
    }
    error[0]=0;
    assert(!docx_csl(&p,"unknown") && error[0]);
    ce_citation_prepared_free(snapshot);
    ce_citation_style_free(style);
    free(p.body.data);
    free(p.relationships.data);
}

static void formats(void) {
    CeCslOutput *runs=ce_csl_output_new(NULL,error,sizeof error);
    const char *url="https://example.org/ref?x=1&y=2";
    assert(runs && ce_csl_output_append(runs,"a\t\r\nb",5,
        CE_CSL_BOLD|CE_CSL_SMALL_CAPS|CE_CSL_UNDERLINE|CE_CSL_SUBSCRIPT,url,error,sizeof error));
    DocxParts parts={.error=error,.capacity=sizeof error};
    assert(output_runs(&parts,runs));
    assert(strstr(parts.body.data,"<w:hyperlink r:id=\"rIdLink1\">"));
    assert(strstr(parts.relationships.data,"example.org/ref?x=1&amp;y=2"));
    assert(strstr(parts.body.data,"<w:b/>") && strstr(parts.body.data,"<w:smallCaps/>") &&
           strstr(parts.body.data,"<w:u w:val=\"single\"/>") && strstr(parts.body.data,"w:val=\"subscript\""));
    assert(strstr(parts.body.data,"</w:t><w:tab/><w:br/><w:t"));
    ce_csl_output_free(runs);
    runs=ce_csl_output_new(NULL,error,sizeof error);
    assert(runs && ce_csl_output_append(runs,"X",1,CE_CSL_OBLIQUE,NULL,error,sizeof error));
    error[0]=0;
    assert(!output_runs(&parts,runs) && error[0]);
    ce_csl_output_free(runs);
    free(parts.body.data);
    free(parts.relationships.data);
    error[0]=0;
    assert(!docx_csl(&parts,"c1") && error[0]);
}

int main(void) {
    CeDocument *doc=manuscript();
    char *before=ce_document_export_json(doc);
    assert(before);
    for(int p=CE_CITATION_PROFILE_APA;p<=CE_CITATION_PROFILE_GBT;p++)
        profile(doc,(CeCitationProfile)p);
    char *after=ce_document_export_json(doc);
    assert(after && !strcmp(before,after));
    free(before); free(after); ce_document_free(doc);
    check_xml(docx_styles_xml());
    for(int i=1;i<=6;i++) {
        char style[48],outline[48];
        snprintf(style,sizeof style,"w:styleId=\"Heading%d\"",i);
        snprintf(outline,sizeof outline,"<w:outlineLvl w:val=\"%d\"/>",i-1);
        assert(strstr(docx_styles_xml(),style) && strstr(docx_styles_xml(),outline));
    }
    formats();
    return 0;
}
