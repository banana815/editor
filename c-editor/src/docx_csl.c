#include "docx_parts.h"
#include <inttypes.h>
#include <stdio.h>

/* CSL outputs own validated UTF-8 and carry the final effective format of each
 * run. Word uses separate inline nodes for tabs and hard breaks. */
static bool run_text(PublishBuffer *body,const CeCslOutputRun *run) {
    size_t start=0;
    for(size_t i=0;i<=run->byte_length;i++) {
        char ch=run->text[i];
        if(ch && ch!='\t' && ch!='\n' && ch!='\r') continue;
        if(i>start && !(puts_b(body,"<w:t xml:space=\"preserve\">") &&
              docx_xml(body,run->text+start,i-start) && puts_b(body,"</w:t>"))) return false;
        if(!ch) break;
        if(!puts_b(body,ch=='\t'?"<w:tab/>":"<w:br/>")) return false;
        if(ch=='\r' && run->text[i+1]=='\n') i++;
        start=i+1;
    }
    return true;
}

static bool output_runs(DocxParts *parts,const CeCslOutput *output) {
    PublishBuffer *body=&parts->body;
    if(!output) return docx_fail(parts,"缺少引文排版内容，无法导出 Word");
    for(size_t i=0;i<ce_csl_output_run_count(output);i++) {
        const CeCslOutputRun *run=ce_csl_output_run(output,i);
        unsigned f=run->format;
        if(f & ~(unsigned)(CE_CSL_BOLD|CE_CSL_ITALIC|CE_CSL_SMALL_CAPS|CE_CSL_UNDERLINE|
                            CE_CSL_SUPERSCRIPT|CE_CSL_SUBSCRIPT))
            return docx_fail(parts,"Word 无法准确呈现当前 CSL 字体样式（如细体或倾斜体）");
        if(run->href) {
            size_t id;
            if(!docx_external_link(parts,run->href,&id)) return false;
            char link[80];
            snprintf(link,sizeof link,"<w:hyperlink r:id=\"rIdLink%zu\">",id);
            puts_b(body,link);
        }
        puts_b(body,"<w:r>");
        if(f) {
            puts_b(body,"<w:rPr>");
            if(f&CE_CSL_BOLD) puts_b(body,"<w:b/><w:bCs/>");
            if(f&CE_CSL_ITALIC) puts_b(body,"<w:i/><w:iCs/>");
            if(f&CE_CSL_SMALL_CAPS) puts_b(body,"<w:smallCaps/>");
            if(f&CE_CSL_UNDERLINE) puts_b(body,"<w:u w:val=\"single\"/>");
            if(f&CE_CSL_SUPERSCRIPT) puts_b(body,"<w:vertAlign w:val=\"superscript\"/>");
            if(f&CE_CSL_SUBSCRIPT) puts_b(body,"<w:vertAlign w:val=\"subscript\"/>");
            puts_b(body,"</w:rPr>");
        }
        if(!run_text(body,run)) return false;
        puts_b(body,"</w:r>");
        if(run->href) puts_b(body,"</w:hyperlink>");
        if(body->failed) return false;
    }
    return true;
}

static bool bibliography_paragraph(DocxParts *parts,const CeCslOutput *output,
        uint64_t line,uint64_t before,bool indent,bool hanging) {
    PublishBuffer *body=&parts->body;
    char spacing[144];
    snprintf(spacing,sizeof spacing,"<w:spacing w:beforeLines=\"%" PRIu64 "\" w:after=\"0\" "
        "w:line=\"%" PRIu64 "\" w:lineRule=\"auto\"/>",before,line);
    puts_b(body,"<w:p><w:pPr><w:pStyle w:val=\"Bibliography\"/>");
    puts_b(body,spacing);
    if(hanging) puts_b(body,indent?"<w:ind w:left=\"1160\" w:hanging=\"720\"/>":
                                   "<w:ind w:left=\"720\" w:hanging=\"720\"/>");
    else if(indent) puts_b(body,"<w:ind w:left=\"440\"/>");
    puts_b(body,"</w:pPr>");
    return output_runs(parts,output) && puts_b(body,"</w:p>");
}

/* The shared grid spans the 6.5-inch text area. Keep numbering in its own
 * editable cell even for long labels that wrap. No table style/borders. */
static const char table_start[]=
    "<w:tbl><w:tblPr><w:tblW w:w=\"9360\" w:type=\"dxa\"/><w:tblLayout w:type=\"fixed\"/>"
    "<w:tblCellMar><w:top w:w=\"0\" w:type=\"dxa\"/><w:left w:w=\"0\" w:type=\"dxa\"/>"
    "<w:bottom w:w=\"0\" w:type=\"dxa\"/><w:right w:w=\"0\" w:type=\"dxa\"/></w:tblCellMar></w:tblPr>"
    "<w:tblGrid><w:gridCol w:w=\"720\"/><w:gridCol w:w=\"8640\"/></w:tblGrid>";

static bool bibliography(DocxParts *parts,const CeCitationCache *cache) {
    const CeCslBibliographyOptions *options=ce_citation_cache_bibliography_options(cache);
    if(!options) return docx_fail(parts,"缺少新生成的参考文献排版信息");
    if(options->alignment==CE_CSL_BIBLIOGRAPHY_ALIGN_MARGIN)
        return docx_fail(parts,"Word 暂不支持 CSL 参考文献的页边编号对齐方式");
    uint64_t line=(uint64_t)options->line_spacing*240;
    uint64_t lines_before=(uint64_t)options->entry_spacing*options->line_spacing;
    /* Word's signed integer spacing attributes use 240ths of a line for
     * paragraph leading and hundredths of a line for the inter-entry gap. */
    if(line>INT32_MAX || lines_before>INT32_MAX/100)
        return docx_fail(parts,"CSL 参考文献间距超过 Word 可表达的范围");
    uint64_t before=lines_before*100;
    PublishBuffer *body=&parts->body;
    bool table=false,previous=false;
    for(size_t i=0;i<ce_citation_cache_entry_count(cache);i++) {
        const CeCitationCacheEntry *entry=ce_citation_cache_entry(cache,i);
        if(!entry->visible) continue;
        for(size_t j=0;j<entry->row_count;j++) {
            const CeCitationCacheRow *row=entry->rows+j;
            uint64_t gap=previous && j==0?before:0;
            bool columns=row->kind==CE_CSL_BIBLIOGRAPHY_TWO_COLUMNS;
            if(columns!=table) {
                puts_b(body,columns?table_start:"</w:tbl>");
                table=columns;
            }
            if(columns) {
                puts_b(body,"<w:tr><w:tc><w:tcPr><w:tcW w:w=\"720\" w:type=\"dxa\"/></w:tcPr>");
                if(!bibliography_paragraph(parts,row->left,line,gap,false,false)) return false;
                puts_b(body,"</w:tc><w:tc><w:tcPr><w:tcW w:w=\"8640\" w:type=\"dxa\"/></w:tcPr>");
            }
            if(!bibliography_paragraph(parts,row->body,line,gap,row->kind==CE_CSL_BIBLIOGRAPHY_INDENT,
                                       options->hanging_indent)) return false;
            if(columns) puts_b(body,"</w:tc></w:tr>");
            previous=true;
        }
    }
    if(table) puts_b(body,"</w:tbl>");
    return !body->failed;
}

bool docx_csl(DocxParts *parts,const char *citation_id) {
    if(!parts->snapshot) return docx_fail(parts,"缺少引文来源，无法导出 Word");
    if(!citation_id)
        return bibliography(parts,ce_citation_prepared_bibliography(parts->snapshot));
    const CeCitationCache *cache=ce_citation_prepared_citation(parts->snapshot,citation_id);
    const CeCslOutput *output=ce_citation_cache_citation_output(cache);
    if(!output || !ce_csl_output_text_bytes(output))
        return docx_fail(parts,"缺少新生成的引文正文，无法导出 Word");
    return puts_b(&parts->body,"<w:p>") && output_runs(parts,output) && puts_b(&parts->body,"</w:p>");
}
