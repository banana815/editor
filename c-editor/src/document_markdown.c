/* Blocks own their private TipTap tree. Inline parsing is deferred until all
 * definitions are known, including those inside a quote or list item. */
#include "document_internal.h"
#include "document_publish.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *s; size_t n; } Slice;
typedef struct { uint32_t start, end; } Line;
typedef struct { char *s; size_t n, cap; } Buffer;
typedef struct { Slice label; char *note; size_t order; } Definition;
typedef struct { cJSON *content; Buffer source; bool table_cell; } Pending;
typedef struct {
    const char *source, *error;
    size_t values, attribute_bytes, work;
    Definition *defs;
    size_t ndefs, cdefs;
    Pending *pending;
    size_t npending, cpending;
    char html_error[256];
    bool editing_table;
} Markdown;

static bool problem(Markdown *m, const char *why) {
    if (!m->error) m->error = why;
    return false;
}
static bool memory(Markdown *m) { return problem(m, "Out of memory importing Markdown"); }
static bool depth_error(Markdown *m) { return problem(m, "Markdown nesting exceeds 64 levels"); }
static bool charge(Markdown *m, size_t n) {
    if (n > CE_MARKDOWN_MAX_VALUES - m->values)
        return problem(m, "Markdown exceeds 250,000 JSON values");
    m->values += n;
    return true;
}
/* Lookahead for unmatched inline syntax and repeated styling of nested runs
 * share a budget across the manuscript, including recursive link labels. */
static bool work(Markdown *m, size_t n) {
    if (n > m->work) return problem(m, "Markdown inline work limit exceeded");
    m->work -= n;
    return true;
}
/* Keep the old allocation on failure. All parser scratch uses the same
 * allocator as the tree so an allocation-failure sweep exercises both. */
static void *grow(Markdown *m, void *old, size_t used, size_t *cap,
                  size_t need, size_t width, size_t limit) {
    if (need <= *cap) return old;
    if (need > limit) {
        problem(m, "Markdown working data exceeds the import limit");
        return old;
    }
    size_t next = *cap ? *cap * 2 : 16;
    if (next < need) next = need;
    if (next > limit) next = limit;
    void *p = cJSON_malloc(next * width);
    if (!p) { memory(m); return old; }
    if (used) memcpy(p, old, used * width);
    cJSON_free(old);
    *cap = next;
    return p;
}
static bool put(Markdown *m, Buffer *b, const char *s, size_t n) {
    b->s = grow(m, b->s, b->n, &b->cap, b->n + n + 1, 1, CE_MARKDOWN_MAX_BYTES + 1);
    if (m->error) return false;
    if (n) memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = 0;
    return true;
}
static Slice tail(Slice s, size_t n) { return (Slice){s.s + n, s.n - n}; }
static bool hspace(char c) { return c == ' ' || c == '\t'; }
static bool whitespace(char c) { return hspace(c) || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
static size_t indent(Slice s) {
    size_t n = 0;
    while (n < s.n && hspace(s.s[n])) ++n;
    return n;
}
static Slice rtrim(Slice s) {
    while (s.n && hspace(s.s[s.n - 1])) --s.n;
    return s;
}
static size_t run(Slice s, char c) {
    size_t n = 0;
    while (n < s.n && s.s[n] == c) ++n;
    return n;
}
static bool punctuation(char c) {
    return (c >= '!' && c <= '/') || (c >= ':' && c <= '@') ||
           (c >= '[' && c <= '`') || (c >= '{' && c <= '~');
}
/* These are the entities used by Markdown publication. Decode once, after
 * recognizing syntax, so an escaped character cannot start a construct. */
static bool decode(Markdown *m, Buffer *b, Slice s) {
    static const struct { const char *entity; size_t n; char c; } entities[] = {
        {"&amp;",5,'&'}, {"&lt;",4,'<'}, {"&gt;",4,'>'}, {"&quot;",6,'"'}, {"&#39;",5,'\''},
        {"&#32;",5,' '}, {"&#9;",4,'\t'}
    };
    size_t start = 0, i = 0;
    while (i < s.n) {
        char c = s.s[i];
        size_t width = 0;
        if (c == '\\' && i + 1 < s.n && punctuation(s.s[i + 1])) {
            c = s.s[i + 1]; width = 2;
        } else if (c == '&') {
            for (size_t j = 0; j < sizeof entities / sizeof *entities; ++j)
                if (entities[j].n <= s.n - i && !memcmp(s.s + i, entities[j].entity, entities[j].n)) {
                    width = entities[j].n; c = entities[j].c; break;
                }
        }
        if (!width) { ++i; continue; }
        if (!put(m, b, s.s + start, i - start) || !put(m, b, &c, 1)) return false;
        i += width;
        start = i;
    }
    return put(m, b, s.s + start, s.n - start);
}
static cJSON *content(cJSON *node) { return cJSON_GetObjectItemCaseSensitive(node, "content"); }
/* Every created JSON value, including type strings and arrays, is charged
 * before allocation. Once attached, a child always belongs to the root. */
static cJSON *node(Markdown *m, cJSON *parent, const char *type, bool container) {
    if (!charge(m, container ? 3 : 2)) return NULL;
    cJSON *n = cJSON_CreateObject();
    if (!n || !cJSON_AddStringToObject(n, "type", type) ||
        (container && !cJSON_AddArrayToObject(n, "content")) ||
        (parent && !cJSON_AddItemToArray(parent, n))) {
        cJSON_Delete(n); memory(m); return NULL;
    }
    return n;
}
static bool string_attr(Markdown *m, cJSON *n, const char *key, const char *value) {
    /* A long URL or footnote may occur on many separately styled words. */
    size_t size = strlen(value);
    if (size > CE_MARKDOWN_MAX_BYTES - m->attribute_bytes)
        return problem(m, "Expanded Markdown attributes exceed 16 MiB");
    m->attribute_bytes += size;
    if (!charge(m, 2)) return false;
    cJSON *a = cJSON_AddObjectToObject(n, "attrs");
    return (a && cJSON_AddStringToObject(a, key, value)) || memory(m);
}
static bool number_attr(Markdown *m, cJSON *n, const char *key, unsigned value) {
    if (!charge(m, 2)) return false;
    cJSON *a = cJSON_AddObjectToObject(n, "attrs");
    return (a && cJSON_AddNumberToObject(a, key, value)) || memory(m);
}
static cJSON *text_node(Markdown *m, cJSON *out, const char *s) {
    cJSON *n = node(m, out, "text", false);
    if (!n || !charge(m, 1)) return NULL;
    if (!cJSON_AddStringToObject(n, "text", s)) { memory(m); return NULL; }
    return n;
}
static bool ensure_paragraph(Markdown *m, cJSON *out, bool list_item) {
    if (!out->child) return node(m, out, "paragraph", true) != NULL;
    if (!list_item || !strcmp(cJSON_GetObjectItemCaseSensitive(out->child, "type")->valuestring, "paragraph"))
        return true;
    cJSON *blank = node(m, NULL, "paragraph", true);
    if (blank && cJSON_InsertItemInArray(out, 0, blank)) return true;
    cJSON_Delete(blank);
    return memory(m);
}

typedef enum { BLANK, PROSE, HEADING, FENCE, RULE, QUOTE, BULLET, ORDERED, TASK, DEFINITION } BlockKind;
typedef struct {
    BlockKind kind;
    size_t indent, body, width;
    unsigned number;
    bool checked;
} Marker;

static Slice line_text(const Markdown *m, Line l) {
    return (Slice){m->source + l.start, l.end - l.start};
}
static Marker marker(Slice line) {
    Marker b = {.kind = PROSE, .indent = indent(line)};
    Slice s = tail(line, b.indent);
    if (!s.n) { b.kind = BLANK; return b; }
    char c = s.s[0];
    size_t n = (c == '#' || c == '~' || c == '`') ? run(s, c) : 0;
    if (c == '>') {
        b.kind = QUOTE;
        b.body = b.indent + 1 + (s.n > 1 && hspace(s.s[1]));
    } else if (c == '#' && n <= 6 && (n == s.n || hspace(s.s[n]))) {
        b.kind = HEADING; b.number = (unsigned)n; b.body = b.indent + n;
    } else if ((c == '~' || c == '`') && b.indent <= 3 && n >= 3 &&
               (c != '`' || !memchr(s.s + n, c, s.n - n))) {
        b.kind = FENCE; b.width = n; b.body = b.indent + n;
    } else if (c == '[' && s.n >= 5 && s.s[1] == '^') {
        size_t i = 2;
        while (i < s.n && s.s[i] != ']' && s.s[i] != '[') ++i;
        if (i > 2 && i + 1 < s.n && s.s[i] == ']' && s.s[i + 1] == ':') {
            b.kind = DEFINITION; b.width = i - 2; b.body = b.indent + i + 2;
        }
    } else {
        if (c == '-' || c == '*' || c == '_') {
            size_t count = 0, i = 0;
            for (; i < s.n; ++i) {
                if (s.s[i] == c) ++count;
                else if (!hspace(s.s[i])) break;
            }
            if (i == s.n && count >= 3) { b.kind = RULE; return b; }
        }
        size_t width = 0;
        if (c == '-' || c == '*' || c == '+') {
            width = 1;
        } else if (c >= '0' && c <= '9') {
            size_t i = 0;
            while (i < s.n && i < 9 && s.s[i] >= '0' && s.s[i] <= '9')
                b.number = b.number * 10 + (unsigned)(s.s[i++] - '0');
            if (i < s.n && (s.s[i] == '.' || s.s[i] == ')')) width = i + 1;
        }
        if (width && (width == s.n || hspace(s.s[width]))) {
            b.kind = c >= '0' && c <= '9' ? ORDERED : BULLET;
            b.body = b.indent + width + (width < s.n);
            Slice text=tail(line,b.body);
            if (b.kind==BULLET && text.n>=3 && text.s[0]=='[' && text.s[2]==']' &&
                (text.s[1]==' ' || text.s[1]=='x' || text.s[1]=='X') &&
                (text.n==3 || hspace(text.s[3]))) {
                b.kind=TASK;
                b.checked=text.s[1]!=' ';
                b.width=3+(text.n>3);
            }
        }
    }
    return b;
}
static bool defer_inline(Markdown *m, cJSON *block, Buffer *b) {
    if (!b->n) return true;
    m->pending = grow(m, m->pending, m->npending, &m->cpending, m->npending + 1,
                      sizeof *m->pending, CE_MARKDOWN_MAX_VALUES);
    if (m->error) return false;
    m->pending[m->npending++] = (Pending){content(block), *b};
    *b = (Buffer){0};
    return true;
}
static bool paragraph(Markdown *m, cJSON *out, Line *lines, size_t count, Marker b) {
    bool heading = b.kind == HEADING, hard = false;
    cJSON *block = node(m, out, heading ? "heading" : "paragraph", true);
    if (!block || (heading && !number_attr(m, block, "level", b.number))) return false;
    Buffer text = {0};
    for (size_t i = 0; i < count && !m->error; ++i) {
        Slice s = line_text(m, lines[i]);
        if (heading) s = tail(s, b.body);
        s = tail(s, indent(s));
        Slice body = rtrim(s);
        if (heading && body.n && body.s[body.n - 1] == '#') {
            size_t end = body.n;
            while (end && body.s[end - 1] == '#') --end;
            if (!end || hspace(body.s[end - 1])) body = rtrim((Slice){body.s, end});
        }
        if (i && !put(m, &text, hard ? "\n" : " ", 1)) break;
        put(m, &text, body.s, body.n);
        hard = s.n >= 2 && s.s[s.n - 1] == ' ' && s.s[s.n - 2] == ' ';
    }
    if (!m->error) defer_inline(m, block, &text);
    cJSON_free(text.s);
    return !m->error;
}
typedef struct { char c; size_t width; } Fence;
static bool closes_fence(Slice s, Fence fence) {
    size_t pad = indent(s);
    if (pad > 3) return false;
    s = rtrim(tail(s, pad));
    return s.n >= fence.width && run(s, fence.c) == s.n;
}
/* Only a paragraph admits an unprefixed continuation in a quote/list. In
 * particular, prose-looking lines inside a fence cannot extend its container. */
static bool lazy_paragraph(Slice line, Fence *fence) {
    if (fence->width) {
        if (closes_fence(line, *fence)) fence->width = 0;
        return false;
    }
    Marker b = marker(line);
    if (b.kind == FENCE) *fence = (Fence){line.s[b.indent], b.width};
    return b.kind == PROSE;
}
static size_t fenced(Markdown *m, cJSON *out, Line *lines, size_t count, Marker b) {
    Slice first = line_text(m, lines[0]), info = tail(first, b.body);
    info = tail(info, indent(info));
    size_t lang = 0;
    while (lang < info.n && !hspace(info.s[lang])) ++lang;
    Buffer body = {0};
    cJSON *block = node(m, out, "codeBlock", true);
    if (block && lang && put(m, &body, info.s, lang)) string_attr(m, block, "language", body.s);
    body.n = 0;
    Fence fence = {first.s[b.indent], b.width};
    size_t i = 1;
    for (; i < count && !m->error; ++i) {
        Slice line = line_text(m, lines[i]);
        size_t pad = indent(line);
        if (closes_fence(line, fence)) { ++i; break; }
        line = tail(line, pad < b.indent ? pad : b.indent);
        if (i > 1 && !put(m, &body, "\n", 1)) break;
        put(m, &body, line.s, line.n);
    }
    if (!m->error && body.n) text_node(m, content(block), body.s);
    cJSON_free(body.s);
    return i;
}
static int compare_label(Slice a, Slice b) {
    size_t n = a.n < b.n ? a.n : b.n;
    int cmp = memcmp(a.s, b.s, n);
    return cmp ? cmp : (a.n > b.n) - (a.n < b.n);
}
static int definition_order(const void *left, const void *right) {
    const Definition *a = left, *b = right;
    int cmp = compare_label(a->label, b->label);
    return cmp ? cmp : (a->order > b->order) - (a->order < b->order);
}
static const char *lookup(const Markdown *m, Slice label) {
    size_t lo = 0, hi = m->ndefs;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (compare_label(m->defs[mid].label, label) < 0) lo = mid + 1;
        else hi = mid;
    }
    return lo < m->ndefs && !compare_label(m->defs[lo].label, label) ? m->defs[lo].note : NULL;
}
static size_t definition(Markdown *m, Line *lines, size_t count, Marker b) {
    Slice first = line_text(m, lines[0]), body = tail(first, b.body);
    Buffer note = {0};
    if (body.n && hspace(*body.s)) body = tail(body, 1);
    decode(m, &note, body);
    size_t i = 1, empty = 0;
    for (; i < count && !m->error; ++i) {
        Slice s = line_text(m, lines[i]);
        size_t pad = indent(s);
        if (pad <= b.indent || (s.s[b.indent] != '\t' && pad - b.indent < 2)) {
            if (pad == s.n) { ++empty; continue; }
            break;
        }
        s = tail(s, b.indent);
        pad -= b.indent;
        if (s.s[0] == '\t') pad = 1;
        else if (pad > 4) pad = 4;
        if (empty > CE_FOOTNOTE_MAX_BYTES) { problem(m, "Markdown footnote exceeds 4096 bytes"); break; }
        while (empty && !m->error) { put(m, &note, "\n", 1); --empty; }
        if (!put(m, &note, "\n", 1) || !decode(m, &note, tail(s, pad))) break;
        if (note.n > CE_FOOTNOTE_MAX_BYTES) break;
    }
    if (note.n > CE_FOOTNOTE_MAX_BYTES) problem(m, "Markdown footnote exceeds 4096 bytes");
    if (!m->error) {
        m->defs = grow(m, m->defs, m->ndefs, &m->cdefs, m->ndefs + 1,
                       sizeof *m->defs, CE_MARKDOWN_MAX_VALUES);
        if (!m->error) {
            Slice label = {first.s + b.indent + 2, b.width};
            m->defs[m->ndefs] = (Definition){label, note.s, m->ndefs};
            ++m->ndefs;
            return i;
        }
    }
    cJSON_free(note.s);
    return i;
}

static bool blocks(Markdown *, cJSON *, Line *, size_t, unsigned);
/* Optional outer pipes do not introduce empty columns. An escaped pipe is
 * part of a cell, even inside a code span. Keep escapes for the inline pass. */
static size_t pipe_cells(Slice line, Slice cells[CE_TABLE_MAX_COLS], bool *piped) {
    Slice s = rtrim(tail(line,indent(line)));
    size_t start = 0, count = 0;
    *piped = s.n && s.s[0] == '|';
    if (*piped) start = 1;
    for (size_t i = start; i <= s.n; ++i) {
        if (i < s.n && s.s[i] == '\\' && i + 1 < s.n) { ++i; continue; }
        if (i < s.n && s.s[i] != '|') continue;
        if (i == s.n && start == s.n && count) break;
        Slice cell = {s.s + start,i - start};
        if (count < CE_TABLE_MAX_COLS) cells[count] = rtrim(tail(cell,indent(cell)));
        ++count;
        if (i < s.n) *piped = true;
        start = i + 1;
    }
    return count;
}
static const char *delimiter_alignment(Slice s) {
    bool left = s.n && *s.s == ':';
    if (left) s = tail(s,1);
    bool right = s.n && s.s[s.n-1] == ':';
    if (right) --s.n;
    if (!s.n || run(s,'-') != s.n) return NULL;
    return left ? (right ? "center" : "left") : right ? "right" : "";
}
static size_t table_width(Markdown *m, Line *lines, size_t count, const char **align) {
    if (count < 2) return 0;
    Slice delimiters = line_text(m,lines[1]);
    /* Cheap check before scanning either potential row. */
    size_t first = indent(delimiters);
    if (first == delimiters.n || !strchr("|:-",delimiters.s[first])) return 0;
    Slice cells[CE_TABLE_MAX_COLS];
    bool header_pipes,delimiter_pipes;
    size_t cols = pipe_cells(delimiters,cells,&delimiter_pipes);
    for (size_t i = 0; i < cols && i < CE_TABLE_MAX_COLS; ++i)
        if (!(align[i] = delimiter_alignment(cells[i]))) return 0;
    size_t headers = pipe_cells(line_text(m,lines[0]),cells,&header_pipes);
    if ((!header_pipes && !delimiter_pipes) || headers != cols) return 0;
    if (cols > CE_TABLE_MAX_COLS) { problem(m,"Markdown tables support up to 32 columns"); return 0; }
    return cols;
}
static bool charge_html(Markdown *m,const cJSON *n,unsigned depth) {
    if (depth>CE_MARKDOWN_MAX_DEPTH) return depth_error(m);
    if (!charge(m,1)) return false;
    for (const cJSON *child=n->child;child;child=child->next)
        if (!charge_html(m,child,depth+1)) return false;
    return true;
}
static bool html_start(Slice s,const char *tag) {
    size_t n=strlen(tag);
    return s.n>n && !memcmp(s.s,tag,n) && (s.s[n]=='>' || hspace(s.s[n]));
}
static bool markdown_row(Markdown *m,cJSON *table,Slice *cells,size_t count,
                         const char **align,size_t width,bool header) {
    cJSON *row = node(m,content(table),"tableRow",true);
    for (size_t i = 0; row && i < width; ++i) {
        cJSON *cell = node(m,content(row),header ? "tableHeader" : "tableCell",true);
        if (!cell || (*align[i] && !string_attr(m,cell,"textAlign",align[i]))) return false;
        if (i<count && html_start(cells[i],"<p") && cells[i].n>=4 &&
            !memcmp(cells[i].s+cells[i].n-4,"</p>",4)) {
            Buffer html={0};
            bool ok=put(m,&html,cells[i].s,cells[i].n) &&
                ce_document_read_cell_html(cell,html.s,m->html_error,sizeof m->html_error);
            cJSON_free(html.s);
            if (!ok) return problem(m,m->html_error);
            if (!charge_html(m,content(cell),0)) return false;
            continue;
        }
        cJSON *p = node(m,content(cell),"paragraph",true);
        if (!p) return false;
        if (i < count && cells[i].n) {
            Buffer text = {0};
            if (!put(m,&text,cells[i].s,cells[i].n) || !defer_inline(m,p,&text)) {
                cJSON_free(text.s); return false;
            }
            m->pending[m->npending-1].table_cell = true;
        }
    }
    return row != NULL;
}
static size_t pipe_table(Markdown *m,cJSON *out,Line *lines,size_t count,const char **align,size_t width) {
    cJSON *table = node(m,out,"table",true);
    Slice cells[CE_TABLE_MAX_COLS];
    bool piped;
    size_t n = pipe_cells(line_text(m,lines[0]),cells,&piped);
    if (!table || !markdown_row(m,table,cells,n,align,width,true)) return 0;
    size_t i = 2;
    for (; i < count && !m->error; ++i) {
        Slice line = line_text(m,lines[i]);
        if (marker(line).kind != PROSE) break;
        n = pipe_cells(line,cells,&piped);
        if (i > CE_TABLE_MAX_ROWS || n > CE_TABLE_MAX_COLS) {
            problem(m,"Markdown table exceeds 200 rows or 32 columns"); break;
        }
        if (m->editing_table && (!piped || n>width)) {
            problem(m,"Each edited row needs pipes and must fit the header width"); break;
        }
        if (!markdown_row(m,table,cells,n,align,width,false)) break;
    }
    return i;
}
static size_t raw_table(Markdown *m,cJSON *out,Line *lines,size_t count) {
    Buffer html={0};
    size_t i=0;
    for (;i<count && !m->error;++i) {
        Slice s=line_text(m,lines[i]);
        if (i && !put(m,&html,"\n",1)) break;
        if (!put(m,&html,s.s,s.n)) break;
        s=rtrim(s);
        if (s.n>=8 && !memcmp(s.s+s.n-8,"</table>",8)) { ++i; break; }
    }
    cJSON *table=html.s && !m->error ? ce_document_read_table_html(html.s,m->html_error,sizeof m->html_error) : NULL;
    cJSON_free(html.s);
    if (!table || !charge_html(m,table,0) || !cJSON_AddItemToArray(out,table)) {
        cJSON_Delete(table);
        problem(m,*m->html_error ? m->html_error : "Invalid Markdown HTML table");
    }
    return i;
}
static size_t list(Markdown *m, cJSON *out, Line *lines, size_t count, Marker first, unsigned depth) {
    bool ordered = first.kind == ORDERED;
    bool task = first.kind == TASK;
    cJSON *group = node(m, out, task ? "taskList" : ordered ? "orderedList" : "bulletList", true);
    if (!group || (ordered && !number_attr(m, group, "start", first.number))) return 0;
    size_t i = 0;
    while (i < count && !m->error) {
        Marker b = marker(line_text(m, lines[i]));
        if (b.kind != first.kind || b.indent != first.indent) break;
        cJSON *item = node(m, content(group), task ? "taskItem" : "listItem", true);
        if (!item) break;
        if (task) {
            if (!charge(m,2)) break;
            cJSON *attrs=cJSON_AddObjectToObject(item,"attrs");
            if (!attrs || !cJSON_AddBoolToObject(attrs,"checked",b.checked)) { memory(m); break; }
        }
        size_t start = i;
        lines[i++].start += (uint32_t)(b.body+b.width);
        Fence fence = {0};
        bool lazy = lazy_paragraph(line_text(m, lines[start]), &fence);
        while (i < count) {
            Slice s = line_text(m, lines[i]);
            size_t pad = indent(s);
            if (pad == s.n || pad >= b.indent + 2) {
                lines[i].start += (uint32_t)(pad < b.body ? pad : b.body);
                lazy = lazy_paragraph(line_text(m, lines[i]), &fence);
            } else if (!lazy || marker(s).kind != PROSE) break;
            ++i;
        }
        if (!blocks(m, content(item), lines + start, i - start, depth + 2) ||
            !ensure_paragraph(m, content(item), true)) break;
    }
    return i;
}
static bool blocks(Markdown *m, cJSON *out, Line *lines, size_t count, unsigned depth) {
    if (depth > CE_MARKDOWN_MAX_DEPTH) return depth_error(m);
    size_t i = 0;
    while (i < count && !m->error) {
        Marker b = marker(line_text(m, lines[i]));
        size_t start = i;
        switch (b.kind) {
        case BLANK: ++i; break;
        case RULE: node(m, out, "horizontalRule", false); ++i; break;
        case HEADING: paragraph(m, out, lines + i++, 1, b); break;
        case FENCE: i += fenced(m, out, lines + start, count - start, b); break;
        case DEFINITION: i += definition(m, lines + start, count - start, b); break;
        case ORDERED: case BULLET: case TASK: i += list(m, out, lines + start, count - start, b, depth); break;
        case QUOTE: {
            cJSON *quote = node(m, out, "blockquote", true);
            if (!quote) return false;
            bool lazy = false;
            Fence fence = {0};
            do {
                if (b.kind == QUOTE) lines[i].start += (uint32_t)b.body;
                lazy = lazy_paragraph(line_text(m, lines[i]), &fence);
                if (++i == count) break;
                b = marker(line_text(m, lines[i]));
            } while (b.kind == QUOTE || (lazy && b.kind == PROSE));
            if (!blocks(m, content(quote), lines + start, i - start, depth + 1) ||
                !ensure_paragraph(m, content(quote), false)) return false;
            break;
        }
        case PROSE: {
            Slice line=line_text(m,lines[i]);
            if (html_start(tail(line,b.indent),"<table")) {
                i+=raw_table(m,out,lines+i,count-i);
                break;
            }
            const char *align[CE_TABLE_MAX_COLS];
            size_t width = table_width(m,lines+i,count-i,align);
            if (m->error) return false;
            if (width) {
                i += pipe_table(m,out,lines+i,count-i,align,width);
                break;
            }
            while (++i < count && marker(line_text(m, lines[i])).kind == PROSE &&
                   !table_width(m,lines+i,count-i,align) && !m->error) {
                Slice next=line_text(m,lines[i]);
                if (html_start(tail(next,indent(next)),"<table")) break;
            }
            paragraph(m, out, lines + start, i - start, b);
            break;
        }
        }
    }
    return !m->error;
}

/* Runs borrow paragraph slices. Matching a delimiter shortens its literal
 * run and marks the enclosed runs. Unmatched syntax therefore survives. */
typedef enum { NORMAL, LITERAL, CODE_SPAN, BREAK, REFERENCE } RunKind;
typedef struct {
    Slice text;
    const char *href, *note;
    size_t anchor;
    unsigned marks;
    RunKind kind;
} Run;
typedef struct Link { struct Link *next; char *href; } Link;
typedef struct { Run *runs; size_t count, cap; Link *links; } Inlines;

static bool add_run(Markdown *m, Inlines *in, Slice s, RunKind kind, const char *href) {
    if (!s.n) return true;
    in->runs = grow(m, in->runs, in->count, &in->cap, in->count + 1,
                    sizeof *in->runs, CE_MARKDOWN_MAX_VALUES);
    if (m->error) return false;
    in->runs[in->count++] = (Run){.text = s, .href = href, .kind = kind,
                                 .marks = kind == CODE_SPAN ? CE_MARK_CODE : 0};
    return true;
}
/* Return the end of an exact matching backtick run, or zero. */
static size_t code_end(Markdown *m, Slice s, size_t width) {
    size_t i = width;
    while (i < s.n) {
        const char *next = memchr(s.s + i, '`', s.n - i);
        if (!next) break;
        i = (size_t)(next - s.s);
        size_t n = run(tail(s, i), '`');
        i += n;
        if (n == width) return work(m, i) ? i : 0;
    }
    work(m, s.n);
    return 0;
}
typedef struct { Slice label, url; size_t end; bool reference; } Bracket;
static Bracket bracket(Markdown *m, Slice s) {
    Bracket b = {0};
    unsigned depth = 1;
    size_t i = 1;
    for (; i < s.n; ++i) {
        char c = s.s[i];
        if (c == '\\' && i + 1 < s.n && punctuation(s.s[i + 1])) ++i;
        else if (c == '`') {
            size_t width = run(tail(s, i), '`');
            size_t end = code_end(m, tail(s, i), width);
            if (m->error) return b;
            i += (end ? end : width) - 1;
        } else if (c == '[' && ++depth > CE_MARKDOWN_MAX_DEPTH) { depth_error(m); return b; }
        else if (c == ']' && !--depth) break;
    }
    if (!work(m, i) || i == s.n) return b;
    b.label = (Slice){s.s + 1, i - 1};
    ++i;
    if (b.label.n > 1 && b.label.s[0] == '^') {
        b.reference = true; b.end = i; return b;
    }
    if (i == s.n || s.s[i] != '(') return b;
    size_t start = ++i;
    if (i < s.n && s.s[i] == '<') {
        start = ++i;
        for (; i < s.n && s.s[i] != '>'; ++i)
            if (s.s[i] == '\\' && i + 1 < s.n && punctuation(s.s[i + 1])) ++i;
        if (!work(m, i - start) || i + 1 >= s.n || s.s[i + 1] != ')') return b;
        b.url = (Slice){s.s + start, i - start};
        b.end = i + 2;
        return b;
    }
    depth = 1;
    for (; i < s.n; ++i) {
        char c = s.s[i];
        if (c == '\\' && i + 1 < s.n && punctuation(s.s[i + 1])) ++i;
        else if (c == '(' && ++depth > CE_MARKDOWN_MAX_DEPTH) { depth_error(m); return b; }
        else if (c == ')' && !--depth) break;
    }
    if (!work(m, i - start) || i == s.n) return b;
    b.url = (Slice){s.s + start, i - start};
    /* Optional titles are outside the supported link syntax. Preserve the
     * entire expression when a bare destination contains a space. */
    if (memchr(b.url.s, ' ', b.url.n)) b.url.n = 0;
    b.end = i + 1;
    return b;
}
typedef struct { size_t index, width; char c; bool can_close; } Opener;
typedef struct { bool open, close; } Flanks;
static Flanks flanks(char c, char before, char after) {
    if (c == '%') return (Flanks){true, true};
    bool left_space = !before || whitespace(before);
    bool right_space = !after || whitespace(after);
    bool left = !right_space && (!punctuation(after) || left_space || punctuation(before));
    bool right = !left_space && (!punctuation(before) || right_space || punctuation(after));
    return (Flanks){left && (c != '_' || !right || punctuation(before)),
                    right && (c != '_' || !left || punctuation(after))};
}
static bool delimiter(Markdown *m, Inlines *in, Opener *open, size_t *count,
                      Slice token, Flanks side, const char *href) {
    char c = token.s[0];
    bool emphasis = c == '*' || c == '_';
    size_t unit = emphasis ? 1 : 2, remaining = token.n;
    unsigned matches = 0;
    while (side.close && remaining >= unit) {
        size_t j = *count;
        while (j) {
            Opener o = open[j - 1];
            if (o.c == c && in->runs[o.index].text.n >= unit &&
                !(emphasis && (side.open || o.can_close) && (o.width + token.n) % 3 == 0 &&
                  (o.width % 3 || token.n % 3))) break;
            --j;
        }
        if (!j) break;
        if (++matches > CE_MARKDOWN_MAX_DEPTH) return depth_error(m);
        *count = j; /* Unmatched inner openers cannot cross this pair. */
        size_t index = open[j - 1].index;
        size_t used = remaining >= 2 && in->runs[index].text.n >= 2 ? 2 : 1;
        unsigned mark = c == '%' ? CE_MARK_COMMENT : c == '~' ? CE_MARK_STRIKE :
                        used == 2 ? CE_MARK_BOLD : CE_MARK_ITALIC;
        if (!work(m, in->count - index)) return false;
        for (size_t k = index + 1; k < in->count; ++k) in->runs[k].marks |= mark;
        remaining -= used;
        in->runs[index].text.n -= used;
        if (in->runs[index].text.n < unit) --*count;
    }
    if (remaining) {
        size_t index = in->count;
        if (!add_run(m, in, tail(token, token.n - remaining), LITERAL, href)) return false;
        if (side.open && remaining >= unit) {
            if (*count == CE_MARKDOWN_MAX_DEPTH) return depth_error(m);
            open[(*count)++] = (Opener){index, token.n, c, side.close};
        }
    }
    return true;
}
static bool scan_inline(Markdown *, Inlines *, Slice, const char *);
static bool link_or_reference(Markdown *m, Inlines *in, Slice raw, Bracket b,
                              const char *outer, bool image) {
    if (b.reference) {
        const char *note = lookup(m, tail(b.label, 1));
        if (!add_run(m, in, raw, note ? REFERENCE : LITERAL, outer)) return false;
        in->runs[in->count - 1].note = note;
        return true;
    }
    if (outer || image || !b.label.n) return add_run(m, in, raw, LITERAL, outer);
    Buffer url = {0};
    if (!decode(m, &url, b.url)) { cJSON_free(url.s); return false; }
    if (!ce_publish_safe_link(url.s)) {
        cJSON_free(url.s);
        return add_run(m, in, raw, LITERAL, NULL);
    }
    Link *link = cJSON_malloc(sizeof *link);
    if (!link) { cJSON_free(url.s); return memory(m); }
    *link = (Link){in->links, url.s};
    in->links = link;
    return scan_inline(m, in, b.label, link->href);
}
static bool scan_inline(Markdown *m, Inlines *in, Slice s, const char *href) {
    Opener open[CE_MARKDOWN_MAX_DEPTH];
    size_t nopen = 0, start = 0, i = 0;
    while (i < s.n && !m->error) {
        char c = s.s[i];
        if (c == '\\' && i + 1 < s.n && punctuation(s.s[i + 1])) { i += 2; continue; }
        if (c != '`' && c != '*' && c != '_' && c != '~' && c != '%' && c != '[' && c != '\n') {
            ++i; continue;
        }
        Slice rest = tail(s, i);
        size_t width = c == '[' || c == '\n' ? 1 : run(rest, c);
        size_t end = width;
        Bracket b = {0};
        Flanks side = {0};
        if (c == '`') {
            end = code_end(m, rest, width);
            if (!end) { i += width; continue; }
        } else if (c == '[') {
            b = bracket(m, rest);
            if (!b.end) { ++i; continue; }
            end = b.end;
        } else if (c != '\n') {
            if ((c == '%' || c == '~') && width == 1) { ++i; continue; }
            side = flanks(c, i ? s.s[i - 1] : 0, i + width < s.n ? s.s[i + width] : 0);
            if (!side.open && !(side.close && nopen)) { i += width; continue; }
        }
        if (!add_run(m, in, (Slice){s.s + start, i - start}, NORMAL, href)) return false;
        Slice token = {rest.s, end};
        if (c == '`') {
            Slice body = {rest.s + width, end - 2 * width};
            if (body.n > 1 && body.s[0] == ' ' && body.s[body.n - 1] == ' ' && run(body, ' ') != body.n)
                body = (Slice){body.s + 1, body.n - 2};
            if (!add_run(m, in, body, CODE_SPAN, href)) return false;
        } else if (c == '[') {
            if (!link_or_reference(m, in, token, b, href, i && s.s[i - 1] == '!')) return false;
        } else if (c == '\n') {
            if (!add_run(m, in, token, BREAK, href)) return false;
        } else if (!delimiter(m, in, open, &nopen, token, side, href)) return false;
        i += end;
        start = i;
    }
    return !m->error && add_run(m, in, tail(s, start), NORMAL, href);
}
/* A reference annotates the preceding word across style boundaries. A
 * standalone or consecutive reference keeps its own visible, editable anchor. */
static bool anchor_notes(Markdown *m, Inlines *in) {
    for (size_t i = 0; i < in->count; ++i) {
        Run *ref = &in->runs[i];
        if (ref->kind != REFERENCE) continue;
        bool anchored = false;
        for (size_t j = i; j;) {
            Run *r = &in->runs[--j];
            if (!work(m, 1)) return false;
            if (!r->text.n) continue;
            if (r->note || r->kind == BREAK) break;
            size_t at = r->text.n;
            while (at && !whitespace(r->text.s[at - 1])) --at;
            if (at == r->text.n) break;
            r->anchor = at; r->note = ref->note; anchored = true;
            if (at) break;
        }
        if (anchored) ref->text.n = 0;
        ref->kind = LITERAL;
    }
    return true;
}
typedef struct { unsigned marks; const char *href, *note; } Style;
typedef struct { cJSON *out; Buffer text; Style style; bool table_cell; } Writer;
static bool flush(Markdown *m, Writer *w) {
    if (!w->text.n) return true;
    cJSON *text = text_node(m, w->out, w->text.s);
    if (!text) return false;
    w->text.n = 0;
    Style s = w->style;
    if (!s.marks && !s.href && !s.note) return true;
    if (!charge(m, 1)) return false;
    cJSON *marks = cJSON_AddArrayToObject(text, "marks");
    if (!marks) return memory(m);
    static const struct { unsigned bit; const char *type; } types[] = {
        {CE_MARK_BOLD,"bold"}, {CE_MARK_ITALIC,"italic"}, {CE_MARK_STRIKE,"strike"},
        {CE_MARK_CODE,"code"}, {CE_MARK_COMMENT,"notelabComment"}
    };
    for (size_t i = 0; i < sizeof types / sizeof *types; ++i)
        if ((s.marks & types[i].bit) && !node(m, marks, types[i].type, false)) return false;
    if (s.href) {
        cJSON *mark = node(m, marks, "link", false);
        if (!mark || !string_attr(m, mark, "href", s.href)) return false;
    }
    if (s.note) {
        cJSON *mark = node(m, marks, "notelabFootnote", false);
        if (!mark || !string_attr(m, mark, "note", s.note)) return false;
    }
    return true;
}
static bool emit(Markdown *m, Writer *w, Slice text, RunKind kind, Style style) {
    if (!text.n) return true;
    if (w->style.marks != style.marks || w->style.href != style.href || w->style.note != style.note) {
        if (!flush(m, w)) return false;
        w->style = style;
    }
    if (kind == NORMAL) return decode(m, &w->text, text);
    size_t start = w->text.n;
    if (!put(m, &w->text, text.s, text.n)) return false;
    if (kind == CODE_SPAN) {
        size_t pos = start;
        for (size_t i = start; i < w->text.n; ++i) {
            if (w->table_cell && w->text.s[i] == '|') {
                size_t slashes = 0;
                while (slashes < pos-start && w->text.s[pos-slashes-1] == '\\') ++slashes;
                pos -= (slashes+1)/2;
            }
            w->text.s[pos++] = w->text.s[i] == '\n' ? ' ' : w->text.s[i];
        }
        w->text.n = pos;
        w->text.s[pos] = 0;
    }
    return true;
}
static bool inline_block(Markdown *m, Pending *block) {
    Inlines in = {0};
    Writer w = {.out = block->content,.table_cell = block->table_cell};
    Slice s = {block->source.s, block->source.n};
    if (scan_inline(m, &in, s, NULL) && anchor_notes(m, &in)) {
        for (size_t i = 0; i < in.count && !m->error; ++i) {
            Run *r = &in.runs[i];
            if (r->kind == BREAK) {
                if (flush(m, &w)) node(m, w.out, "hardBreak", false);
            } else {
                Style style = {r->marks, r->href, NULL};
                if (r->anchor && !emit(m, &w, (Slice){r->text.s, r->anchor}, r->kind, style)) break;
                style.note = r->note;
                emit(m, &w, tail(r->text, r->anchor), r->kind, style);
            }
        }
        if (!m->error) flush(m, &w);
    }
    cJSON_free(w.text.s);
    cJSON_free(in.runs);
    while (in.links) {
        Link *next = in.links->next;
        cJSON_free(in.links->href); cJSON_free(in.links); in.links = next;
    }
    return !m->error;
}
/* Include content arrays, marks and attribute objects in the depth limit. */
static bool bounded_depth(const cJSON *n, unsigned depth) {
    if (!cJSON_IsObject(n) && !cJSON_IsArray(n)) return true;
    if (depth == CE_MARKDOWN_MAX_DEPTH) return false;
    for (const cJSON *child = n->child; child; child = child->next)
        if (!bounded_depth(child, depth + 1)) return false;
    return true;
}
static Line next_line(const char *data, size_t size, size_t *at) {
    size_t start = *at, end = start;
    while (end < size && data[end] != '\n' && data[end] != '\r') ++end;
    size_t next = end;
    if (next < size) {
        ++next;
        if (data[end] == '\r' && next < size && data[next] == '\n') ++next;
    }
    *at = next;
    return (Line){(uint32_t)start, (uint32_t)end};
}
static cJSON *parse_markdown(const char *data, size_t size, char *error, size_t capacity,bool editing_table) {
    Markdown m = {.source = data, .work = 8u * CE_MARKDOWN_MAX_BYTES,.editing_table=editing_table};
    cJSON *root = node(&m, NULL, "doc", true);
    size_t start = size >= 3 && !memcmp(data, "\xef\xbb\xbf", 3) ? 3 : 0;
    size_t count = 0;
    for (size_t i = start; i < size && !m.error;) {
        Line l = next_line(data, size, &i);
        if (!count && indent(line_text(&m, l)) == l.end - l.start) start = i;
        else ++count;
    }
    Line *lines = count && root ? cJSON_malloc(count * sizeof *lines) : NULL;
    if (count && !lines) memory(&m);
    size_t i = start;
    for (size_t j = 0; j < count && !m.error; ++j) lines[j] = next_line(data, size, &i);
    if (!m.error && blocks(&m, content(root), lines, count, 0))
        ensure_paragraph(&m, content(root), false);
    cJSON_free(lines);
    if (!m.error && m.ndefs > 1) qsort(m.defs, m.ndefs, sizeof *m.defs, definition_order);
    for (size_t j = 0; j < m.npending; ++j) {
        if (!m.error) inline_block(&m, &m.pending[j]);
        cJSON_free(m.pending[j].source.s);
    }
    cJSON_free(m.pending);
    for (size_t j = 0; j < m.ndefs; ++j) cJSON_free(m.defs[j].note);
    cJSON_free(m.defs);
    if (!m.error && !bounded_depth(root, 0)) depth_error(&m);
    if (m.error) {
        if (error && capacity) snprintf(error, capacity, "%s", m.error);
        cJSON_Delete(root);
        return NULL;
    }
    return root;
}
cJSON *ce_document_parse_markdown(const char *data,size_t size,char *error,size_t capacity) {
    return parse_markdown(data,size,error,capacity,false);
}
cJSON *ce_document_parse_table_source(const char *data,size_t size,char *error,size_t capacity) {
    cJSON *root=parse_markdown(data,size,error,capacity,true);
    if (!root) return NULL;
    cJSON *blocks=content(root),*table=NULL;
    if (blocks && blocks->child && !blocks->child->next &&
        !strcmp(cJSON_GetObjectItemCaseSensitive(blocks->child,"type")->valuestring,"table"))
        table=cJSON_DetachItemFromArray(blocks,0);
    else if (error && capacity) snprintf(error,capacity,"Expected one pipe table with a matching delimiter row");
    cJSON_Delete(root);
    return table;
}
