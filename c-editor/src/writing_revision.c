#include "writing_revision.h"
#include "document_publish.h"
#include "writing_internal.h"
#include <stdlib.h>
#include <string.h>

typedef struct { size_t start, end; } Range;
typedef struct {
    const char *text;
    CeRevisionReport report;
    size_t capacity;
    size_t *openers, depth, bracket_capacity;
    size_t words, cjk_chars, max_words, max_cjk_chars;
} Scan;

static const struct { CeRevisionSeverity severity; char message[160]; } rules[] = {
    [CE_REV_COMMENT_LEFT]     = {CE_REV_WARN,  "保留了草稿注释"},
    [CE_REV_UNSAFE_LINK]      = {CE_REV_ERROR, "链接地址为空或不安全"},
    [CE_REV_MISSING_ALT]      = {CE_REV_WARN,  "图片缺少替代文字"},
    [CE_REV_EMPTY_HEADING]    = {CE_REV_WARN,  "标题没有可见文字"},
    [CE_REV_REPEATED_WORD]    = {CE_REV_WARN,  "相邻词语重复"},
    [CE_REV_UNPAIRED_BRACKET] = {CE_REV_WARN,  "括号或引号未配对"},
    [CE_REV_DOUBLE_SPACE]     = {CE_REV_INFO,  "连续半角空格"},
    [CE_REV_LONG_PARAGRAPH]   = {CE_REV_INFO,  "段落较长，可考虑分段"},
    [CE_REV_MIXED_PUNCT]      = {CE_REV_INFO,  "中日韩文字间使用了半角标点"}
};

static bool add_issue(Scan *s, CeRevisionKind kind, size_t start, size_t end) {
    if (s->report.count == CE_REV_MAX_ISSUES) {
        s->report.truncated = true;
        return false;
    }
    if (s->report.count == s->capacity) {
        size_t capacity = s->capacity ? s->capacity * 2 : 8;
        if (capacity > CE_REV_MAX_ISSUES) capacity = CE_REV_MAX_ISSUES;
        CeRevisionIssue *items = realloc(s->report.items, capacity * sizeof *items);
        if (!items) return false;
        s->report.items = items;
        s->capacity = capacity;
    }
    CeRevisionIssue *issue = &s->report.items[s->report.count++];
    issue->kind = kind;
    issue->severity = rules[kind].severity;
    issue->start = start;
    issue->end = end;
    memcpy(issue->message, rules[kind].message, sizeof issue->message);
    return true;
}

static bool visible_text(const char *text, size_t start, size_t end) {
    while (start < end)
        if (ce_writing_visible(ce_writing_next_scalar(text, end, &start))) return true;
    return false;
}

/* A byte offset suffices to recover the opener and its exact selection. */
static bool check_bracket(Scan *s, uint32_t c, size_t start, size_t end) {
    static const uint32_t pairs[][2] = {
        {'(', ')'}, {'[', ']'}, {0xff08, 0xff09}, {0x300c, 0x300d},
        {0x300a, 0x300b}, {0x201c, 0x201d}
    };
    for (size_t i = 0; i < sizeof pairs / sizeof pairs[0]; ++i) {
        if (c == pairs[i][0]) {
            if (s->depth == s->bracket_capacity) {
                if (s->depth == 65536) return false;
                size_t capacity = s->depth ? s->depth * 2 : 16;
                size_t *openers = realloc(s->openers, capacity * sizeof *openers);
                if (!openers) return false;
                s->openers = openers;
                s->bracket_capacity = capacity;
            }
            s->openers[s->depth++] = start;
            return true;
        }
        if (c == pairs[i][1]) {
            if (s->depth) {
                size_t at = s->openers[s->depth - 1];
                if (ce_writing_next_scalar(s->text, start, &at) == pairs[i][0]) {
                    --s->depth;
                    return true;
                }
            }
            return add_issue(s, CE_REV_UNPAIRED_BRACKET, start, end);
        }
    }
    return true;
}

static bool word_scalar(uint32_t c) {
    return ce_writing_visible(c) && !ce_writing_cjk(c) && !ce_writing_separator(c);
}

static size_t word_end(const char *text, size_t at, size_t end) {
    while (at < end) {
        size_t next = at;
        uint32_t c = ce_writing_next_scalar(text, end, &next);
        if (!word_scalar(c)) {
            if ((c != '\'' && c != 0x2019) || next == end) break;
            if (!word_scalar(ce_writing_next_scalar(text, end, &next))) break;
        }
        at = next;
    }
    return at;
}

static unsigned char ascii_lower(unsigned char c) {
    return c >= 'A' && c <= 'Z' ? (unsigned char)(c + 'a' - 'A') : c;
}

static bool same_word(const char *text, Range previous, size_t start, size_t end) {
    size_t length = end - start;
    if (previous.end - previous.start != length) return false;
    for (size_t i = 0; i < length; ++i)
        if (ascii_lower((unsigned char)text[previous.start+i]) !=
            ascii_lower((unsigned char)text[start+i])) return false;
    return true;
}

/* Whitespace delimits a complete CJK token of any length. Inside running
 * text compare up to four preceding scalars. A single scalar needs a space
 * to distinguish "的 的" from ordinary words like "人人". */
static size_t cjk_duplicate(const char *text, Range previous, size_t start, size_t end) {
    size_t at = previous.end, match = 0;
    size_t token = previous.end - previous.start;
    if (token && previous.end < start && token <= end - start &&
        !memcmp(text + previous.start, text + start, token)) return token;
    for (unsigned width = 1; width <= 4 && at > previous.start; ++width) {
        do { --at; } while (((unsigned char)text[at] & 0xc0) == 0x80);
        size_t length = previous.end - at;
        if ((width > 1 || previous.end < start) && length <= end - start &&
            !memcmp(text + at, text + start, length)) match = length;
    }
    return match;
}

static size_t literal_comment_end(const char *text, size_t after_open, size_t end) {
    for (size_t i = after_open; end - i >= 2; ++i)
        if (text[i] == '%' && text[i+1] == '%') return i + 2;
    return 0;
}

/* Each run can cross ordinary style boundaries. A code or comment span
 * breaks word/punctuation adjacency but preserves the paragraph's bracket stack. */
static bool scan_prose(Scan *s, size_t start, size_t end) {
    const char *text = s->text;
    Range word = {0}, cjk = {0};
    size_t duplicate_end = start;
    for (size_t at = start; at < end;) {
        size_t pos = at;
        uint32_t c = ce_writing_next_scalar(text, end, &at);
        if (ce_writing_whitespace(c)) {
            if (c == ' ') {
                while (at < end && text[at] == ' ') ++at;
                if (at - pos > 1 && !add_issue(s, CE_REV_DOUBLE_SPACE, pos, at)) return false;
            }
            continue;
        }
        if (ce_writing_cjk(c)) {
            ++s->cjk_chars;
            if (pos >= duplicate_end) {
                size_t length = cjk_duplicate(text, cjk, pos, end);
                if (length) {
                    duplicate_end = pos + length;
                    if (!add_issue(s, CE_REV_REPEATED_WORD, pos, duplicate_end)) return false;
                }
            }
            if (pos != cjk.end) cjk.start = pos;
            cjk.end = at;
            word = (Range){0};
            continue;
        }
        if (word_scalar(c) && !ce_writing_combining(c)) {
            at = word_end(text, at, end);
            ++s->words;
            if (same_word(text, word, pos, at) && !add_issue(s, CE_REV_REPEATED_WORD, pos, at)) return false;
            word = (Range){pos, at};
        } else {
            if (c == '%' && at < end && text[at] == '%') {
                size_t close = literal_comment_end(text, ++at, end);
                if (close) {
                    if (!add_issue(s, CE_REV_COMMENT_LEFT, pos, close)) return false;
                    at = close;
                }
            } else if ((c == ',' || c == '.' || c == '?' || c == '!') &&
                       cjk.start < cjk.end && cjk.end == pos && at < end) {
                size_t next = at;
                if (ce_writing_cjk(ce_writing_next_scalar(text, end, &next)) &&
                    !add_issue(s, CE_REV_MIXED_PUNCT, pos, at)) return false;
            } else if (!check_bracket(s, c, pos, at)) return false;
            word = (Range){0};
        }
        cjk = (Range){0};
    }
    return true;
}

static bool mark_issue(Scan *s, CeRevisionKind kind, const CeStyleSpan *span, size_t *last) {
    if (*last != SIZE_MAX && s->report.items[*last].end == span->start) {
        s->report.items[*last].end = span->end;
        return true;
    }
    *last = s->report.count;
    return add_issue(s, kind, span->start, span->end);
}

static bool scan_document(Scan *s, const CeDocument *doc) {
    size_t span_index = 0;
    CeStyleSpan span;
    bool have_span = ce_document_span(doc, span_index, &span);
    for (size_t i = 0; i < ce_document_block_count(doc); ++i) {
        CeBlockInfo block;
        if (!ce_document_block_info(doc, i, &block)) return false;
        bool prose = block.kind == CE_BLOCK_PARAGRAPH || block.kind == CE_BLOCK_BULLET ||
            block.kind == CE_BLOCK_ORDERED || block.kind == CE_BLOCK_TASK || block.kind == CE_BLOCK_QUOTE || block.kind == CE_BLOCK_HEADING;
        if (block.kind == CE_BLOCK_IMAGE) {
            const char *alt = ce_document_image_alt(doc, i);
            if (!visible_text(alt, 0, strlen(alt)) && !add_issue(s, CE_REV_MISSING_ALT, block.start, block.end))
                return false;
        }
        size_t run = block.start, comment = SIZE_MAX, link = SIZE_MAX;
        const char *href = "";
        bool visible_heading = false;
        s->words = s->cjk_chars = s->depth = 0;
        for (; have_span && span.start <= block.end; have_span = ce_document_span(doc, ++span_index, &span)) {
            if ((!prose && block.kind != CE_BLOCK_CODE) || span.start == span.end) continue;
            unsigned marks = span.style.marks;
            if (prose && (marks & (CE_MARK_CODE | CE_MARK_COMMENT))) {
                if (!scan_prose(s, run, span.start)) return false;
                run = span.end;
            }
            if (marks & CE_MARK_COMMENT) {
                if (!mark_issue(s, CE_REV_COMMENT_LEFT, &span, &comment)) return false;
            } else if (block.kind == CE_BLOCK_HEADING && !visible_heading) {
                visible_heading = visible_text(s->text, span.start, span.end);
            }
            if ((marks & CE_MARK_LINK) && !ce_publish_safe_link(span.style.link)) {
                if (strcmp(href, span.style.link)) link = SIZE_MAX;
                href = span.style.link;
                if (!mark_issue(s, CE_REV_UNSAFE_LINK, &span, &link)) return false;
            }
        }
        if (!prose) continue;
        if (!scan_prose(s, run, block.end)) return false;
        for (size_t j = 0; j < s->depth; ++j) {
            size_t pos = s->openers[j], end = pos;
            ce_writing_next_scalar(s->text, block.end, &end);
            if (!add_issue(s, CE_REV_UNPAIRED_BRACKET, pos, end)) return false;
        }
        if (block.kind == CE_BLOCK_HEADING) {
            if (!visible_heading && !add_issue(s, CE_REV_EMPTY_HEADING, block.start, block.end)) return false;
        } else if ((s->max_words && s->words > s->max_words) ||
                   (s->max_cjk_chars && s->cjk_chars > s->max_cjk_chars)) {
            if (!add_issue(s, CE_REV_LONG_PARAGRAPH, block.start, block.end)) return false;
        }
    }
    return true;
}

static int compare_issues(const void *left, const void *right) {
    const CeRevisionIssue *a = left, *b = right;
    if (a->start != b->start) return a->start < b->start ? -1 : 1;
    if (a->kind != b->kind) return (int)a->kind - (int)b->kind;
    return a->end < b->end ? -1 : a->end > b->end;
}

void ce_writing_revision_free(CeRevisionReport *report) {
    if (report) {
        free(report->items);
        *report = (CeRevisionReport){0};
    }
}

bool ce_writing_revision_check_with_limits(const CeDocument *doc, size_t max_words,
                                           size_t max_cjk_chars, CeRevisionReport *out) {
    if (!doc || !out) return false;
    Scan scan = {.text = ce_document_text(doc), .max_words = max_words, .max_cjk_chars = max_cjk_chars};
    bool ok = scan_document(&scan, doc);
    free(scan.openers);
    if (!ok && !scan.report.truncated) {
        ce_writing_revision_free(&scan.report);
        return false;
    }
    if (scan.report.count > 1)
        qsort(scan.report.items, scan.report.count, sizeof *scan.report.items, compare_issues);
    ce_writing_revision_free(out);
    *out = scan.report;
    return true;
}

bool ce_writing_revision_check(const CeDocument *doc, CeRevisionReport *out) {
    return ce_writing_revision_check_with_limits(doc, 400, 800, out);
}
