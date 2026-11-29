#include "document_table.h"
#include <string.h>

static const cJSON *field(const cJSON *n, const char *key) {
    return cJSON_GetObjectItemCaseSensitive(n,key);
}
static bool header(const cJSON *cell) {
    const cJSON *type = field(cell,"type");
    return cJSON_IsString(type) && !strcmp(type->valuestring,"tableHeader");
}
bool ce_table_header_row(const cJSON *row) {
    const cJSON *cells = field(row,"content"), *cell;
    cJSON_ArrayForEach(cell,cells) if (!header(cell)) return false;
    return cells && cells->child;
}
static bool open_tag(const CeTableHtml *w, const char *tag, const cJSON *node) {
    void *ctx = w->context;
    if (!w->write(ctx,tag) || (w->attributes && !w->attributes(ctx,node))) return false;
    const cJSON *align = field(field(node,"attrs"),"textAlign");
    if (cJSON_IsString(align) && (!strcmp(align->valuestring,"left") ||
        !strcmp(align->valuestring,"center") || !strcmp(align->valuestring,"right"))) {
        if (!w->write(ctx," style=\"text-align:") || !w->write(ctx,align->valuestring) ||
            !w->write(ctx,"\"")) return false;
    }
    return w->write(ctx,">");
}
bool ce_table_write_html(const cJSON *table, const CeTableHtml *w) {
    void *ctx = w->context;
    if (!open_tag(w,"<table",table)) return false;
    const cJSON *rows = field(table,"content"), *row;
    bool head = true, open = false;
    cJSON_ArrayForEach(row,rows) {
        const cJSON *group = field(field(row,"attrs"),CE_TABLE_ROW_GROUP);
        const cJSON *kind = field(group,"type");
        bool explicit_group = cJSON_IsString(kind) &&
            (!strcmp(kind->valuestring,"thead") || !strcmp(kind->valuestring,"tbody"));
        bool next_head = explicit_group ? !strcmp(kind->valuestring,"thead") : head && ce_table_header_row(row);
        if (!open || next_head != head || explicit_group) {
            if (open && !w->write(ctx,head ? "</thead>" : "</tbody>")) return false;
            if (!open_tag(w,next_head ? "<thead" : "<tbody",explicit_group ? group : NULL)) return false;
            head = next_head;
            open = true;
        }
        if (!open_tag(w,"<tr",row)) return false;
        const cJSON *cell;
        cJSON_ArrayForEach(cell,field(row,"content")) {
            bool th = header(cell);
            if (!open_tag(w,th ? "<th" : "<td",cell)) return false;
            const cJSON *paragraphs = field(cell,"content"), *p;
            cJSON_ArrayForEach(p,paragraphs)
                if (!w->paragraph(ctx,p,p == paragraphs->child && !p->next)) return false;
            if (!w->write(ctx,th ? "</th>" : "</td>")) return false;
        }
        if (!w->write(ctx,"</tr>")) return false;
    }
    return (!open || w->write(ctx,head ? "</thead>" : "</tbody>")) && w->write(ctx,"</table>");
}
