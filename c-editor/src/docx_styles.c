#include "docx_parts.h"

/* Built-in paragraph style IDs and outline levels keep the manuscript usable
 * in Word's Navigation pane and in an editor-generated table of contents. */
#define HEADING(n,level,size) \
    "<w:style w:type=\"paragraph\" w:styleId=\"Heading" n "\"><w:name w:val=\"heading " n "\"/>" \
    "<w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:qFormat/><w:pPr><w:keepNext/>" \
    "<w:keepLines/><w:spacing w:before=\"240\" w:after=\"100\"/><w:outlineLvl w:val=\"" level "\"/>" \
    "</w:pPr><w:rPr><w:b/><w:bCs/><w:sz w:val=\"" size "\"/><w:szCs w:val=\"" size "\"/></w:rPr></w:style>"

#define PARAGRAPH(id) \
    "<w:style w:type=\"paragraph\" w:styleId=\"" id "\"><w:name w:val=\"" id "\"/><w:basedOn w:val=\"Normal\"/>"

const char *docx_styles_xml(void) {
    return "<w:styles xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
        "<w:docDefaults><w:rPrDefault><w:rPr><w:sz w:val=\"22\"/><w:szCs w:val=\"22\"/></w:rPr></w:rPrDefault>"
        "<w:pPrDefault><w:pPr><w:spacing w:after=\"120\" w:line=\"276\" w:lineRule=\"auto\"/>"
        "</w:pPr></w:pPrDefault></w:docDefaults>"
        "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\"><w:name w:val=\"Normal\"/><w:qFormat/></w:style>"
        HEADING("1","0","36") HEADING("2","1","32") HEADING("3","2","28")
        HEADING("4","3","26") HEADING("5","4","24") HEADING("6","5","22")
        PARAGRAPH("Quote") "<w:pPr><w:ind w:left=\"720\" w:right=\"360\"/></w:pPr></w:style>"
        PARAGRAPH("Code") "<w:pPr><w:spacing w:before=\"0\" w:after=\"0\" w:line=\"240\" w:lineRule=\"auto\"/></w:pPr>"
        "<w:rPr><w:rFonts w:ascii=\"Courier New\" w:hAnsi=\"Courier New\"/><w:noProof/></w:rPr></w:style>"
        PARAGRAPH("Caption") "<w:next w:val=\"Normal\"/><w:pPr><w:keepLines/></w:pPr>"
        "<w:rPr><w:sz w:val=\"20\"/><w:szCs w:val=\"20\"/></w:rPr></w:style>"
        PARAGRAPH("Bibliography") "<w:pPr><w:spacing w:before=\"0\" w:after=\"0\"/></w:pPr></w:style>"
        "<w:style w:type=\"character\" w:styleId=\"Hyperlink\"><w:name w:val=\"Hyperlink\"/>"
        "<w:rPr><w:color w:val=\"0563C1\"/><w:u w:val=\"single\"/></w:rPr></w:style></w:styles>";
}
