#include "writing_revision.h"
#include "fault_alloc.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The scanner owns two realloc-backed arrays and never allocates via cJSON. */
#define realloc fault_realloc
#define free fault_free
#include "../src/writing_revision.c"
#undef free
#undef realloc

static CeDocument *load(const char *source, CeFormat format) {
    CeDocument *doc = ce_document_new();
    char error[256];
    assert(doc && ce_document_import(doc, source, format, error, sizeof error));
    return doc;
}

static size_t offset(const char *text, const char *needle) {
    const char *match = strstr(text, needle);
    assert(match);
    return (size_t)(match - text);
}

static void issue(const CeRevisionReport *report, size_t row, CeRevisionKind kind,
                  size_t start, size_t end) {
    assert(row < report->count);
    const CeRevisionIssue *item = &report->items[row];
    if (item->kind != kind || item->start != start || item->end != end)
        fprintf(stderr, "Row %zu: got kind %d [%zu,%zu), expected %d [%zu,%zu)\n",
                row, (int)item->kind, item->start, item->end, (int)kind, start, end);
    assert(item->kind == kind && item->start == start && item->end == end);
    assert(item->severity >= CE_REV_INFO && item->severity <= CE_REV_ERROR && item->message[0]);
}

static void issue_on(const CeRevisionReport *r, size_t row, CeRevisionKind kind,
                     const char *text, const char *needle) {
    size_t at = offset(text, needle);
    issue(r, row, kind, at, at + strlen(needle));
}

static void structure(void) {
    const char *html = "<p>🙂序</p><p><span data-notelab-comment=\"1\">草<b>稿</b></span> / "
        "<a href=\"javascript:bad\">网<i>址</i></a> / <a href=\"\">空</a><a href=\"data:x\">危</a></p>"
        "<h2>　\xE2\x80\x8B</h2><h3></h3>";
    CeDocument *doc = load(html, CE_FORMAT_HTML);
    const char *before_image = "🙂序\n草稿 / 网址 / 空危\n　\xE2\x80\x8B\n";
    assert(!strcmp(ce_document_text(doc), before_image));
    assert(ce_document_insert_node(doc, 0, "{\"type\":\"image\",\"attrs\":{\"caption\":\"caption alone\"}}"));
    const char *text = ce_document_text(doc);
    assert(!strcmp(text + strlen("\xEF\xBF\xBC\n"), before_image));
    uint64_t revision = ce_document_revision(doc);
    char *snapshot = ce_document_export_json(doc);
    assert(snapshot && ce_document_can_undo(doc) && ce_document_is_modified(doc));
    CeRevisionReport a = {0}, b = {0};
    assert(ce_writing_revision_check(doc, &a) && a.count == 7 && !a.truncated);
    issue(&a, 0, CE_REV_MISSING_ALT, 0, 3);
    issue_on(&a, 1, CE_REV_COMMENT_LEFT, text, "草稿");
    issue_on(&a, 2, CE_REV_UNSAFE_LINK, text, "网址");
    issue_on(&a, 3, CE_REV_UNSAFE_LINK, text, "空");
    issue_on(&a, 4, CE_REV_UNSAFE_LINK, text, "危");
    issue_on(&a, 5, CE_REV_EMPTY_HEADING, text, "　\xE2\x80\x8B");
    issue(&a, 6, CE_REV_EMPTY_HEADING, strlen(text), strlen(text));
    assert(a.items[2].severity == CE_REV_ERROR);
    assert(ce_writing_revision_check(doc, &b) && b.count == a.count && !b.truncated);
    for (size_t i = 0; i < a.count; ++i) {
        issue(&b, i, a.items[i].kind, a.items[i].start, a.items[i].end);
        assert(a.items[i].severity == b.items[i].severity && !strcmp(a.items[i].message, b.items[i].message));
    }
    char *after = ce_document_export_json(doc);
    assert(after && !strcmp(snapshot, after) && ce_document_revision(doc) == revision);
    assert(ce_document_is_modified(doc) && ce_document_undo(doc) && !strcmp(ce_document_text(doc), before_image));
    free(after); free(snapshot);
    ce_writing_revision_free(&a); ce_writing_revision_free(&b); ce_document_free(doc);
}

static void prose(void) {
    const char *text = "🙂序\nThe tHE；非常非常好。它的 的用法。don't DON'T\n"
        "缺「配对）\n词   间。𠀀,文.字?段!尾。留%%草稿  中,文%%";
    CeDocument *doc = load(text, CE_FORMAT_TEXT);
    /* Ordinary inline formatting splits tokens, whitespace, and even the delimiters. */
    size_t at = offset(text, "tHE");
    assert(ce_document_style(doc, at + 1, at + 2, CE_MARK_BOLD, NULL, true));
    at = offset(text, "   ");
    assert(ce_document_style(doc, at + 1, at + 2, CE_MARK_ITALIC, NULL, true));
    at = offset(text, "%%");
    assert(ce_document_style(doc, at + 1, at + 2, CE_MARK_BOLD, NULL, true));
    CeRevisionReport r = {0};
    assert(ce_writing_revision_check(doc, &r) && r.count == 12 && !r.truncated);
    issue_on(&r, 0, CE_REV_REPEATED_WORD, text, "tHE");
    at = offset(text, "非常好");
    issue(&r, 1, CE_REV_REPEATED_WORD, at, at + strlen("非常"));
    at = offset(text, "的用");
    issue(&r, 2, CE_REV_REPEATED_WORD, at, at + strlen("的"));
    issue_on(&r, 3, CE_REV_REPEATED_WORD, text, "DON'T");
    issue_on(&r, 4, CE_REV_UNPAIRED_BRACKET, text, "「");
    issue_on(&r, 5, CE_REV_UNPAIRED_BRACKET, text, "）");
    issue_on(&r, 6, CE_REV_DOUBLE_SPACE, text, "   ");
    const char *punct[] = {",", ".", "?", "!"};
    for (size_t i = 0; i < 4; ++i) issue_on(&r, 7+i, CE_REV_MIXED_PUNCT, text, punct[i]);
    issue_on(&r, 11, CE_REV_COMMENT_LEFT, text, "%%草稿  中,文%%");
    ce_document_free(doc);
    text = "中华人民共和国 中华人民共和国";
    doc = load(text, CE_FORMAT_TEXT);
    assert(ce_writing_revision_check(doc, &r) && r.count == 1);
    issue(&r, 0, CE_REV_REPEATED_WORD, strlen("中华人民共和国 "), strlen(text));
    ce_writing_revision_free(&r); ce_document_free(doc);
}

static void exclusions(void) {
    const char *json = "{\"type\":\"doc\",\"content\":["
        "{\"type\":\"codeBlock\",\"content\":[{\"type\":\"text\",\"text\":\"the the  (中,文 %%code%% 非常非常\"}]},"
        "{\"type\":\"horizontalRule\"},{\"type\":\"zoteroCitationBlock\",\"attrs\":{\"cslJson\":\"the the  (中,文\"}},"
        "{\"type\":\"zoteroEndnoteSection\",\"content\":[{\"type\":\"text\",\"text\":\"（  %%注%%\"}]},"
        "{\"type\":\"image\",\"attrs\":{\"alt\":\"山景\",\"caption\":\"  (中,文\"}},"
        "{\"type\":\"heading\",\"content\":[{\"type\":\"text\",\"text\":\"[  %%title%%\",\"marks\":[{\"type\":\"code\"}]}]},"
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"（「《“[(前\"},"
        "{\"type\":\"text\",\"text\":\"the the  (中,文 %%code%% 非常非常\",\"marks\":[{\"type\":\"code\"}]},"
        "{\"type\":\"text\",\"text\":\"后)]”》」）\"}]},"
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"the \"},"
        "{\"type\":\"text\",\"text\":\"x\",\"marks\":[{\"type\":\"code\"}]},{\"type\":\"text\",\"text\":\" the\"}]}]}";
    CeDocument *doc = load(json, CE_FORMAT_JSON);
    CeRevisionReport r = {0};
    assert(ce_writing_revision_check_with_limits(doc, 2, 2, &r) && !r.count && !r.truncated);
    ce_document_free(doc);
    doc = load("<h2><span data-notelab-comment=\"1\">草稿</span></h2>"
               "<p><a href=\"HTTPS://example.org/\">地址</a> <a href=\"#ref\">参考</a>"
               " <a href=\"MAILTO:a@b.com\">邮件</a></p>", CE_FORMAT_HTML);
    assert(ce_writing_revision_check(doc, &r) && r.count == 2);
    issue(&r, 0, CE_REV_COMMENT_LEFT, 0, strlen("草稿"));
    issue(&r, 1, CE_REV_EMPTY_HEADING, 0, strlen("草稿"));
    ce_document_free(doc);
    doc = load("清洁的正文，标点正确。人人有责。\nThe, the. A!文 中. A 中? English, too.\n"
               "only %% once\nnever across paragraphs%%", CE_FORMAT_TEXT);
    assert(ce_writing_revision_check(doc, &r) && !r.count && !r.truncated);
    ce_writing_revision_free(&r); ce_document_free(doc);
}

static void brackets(void) {
    const char *pairs[] = {"(", ")", "[", "]", "（", "）", "「", "」", "《", "》", "“", "”"};
    const char *text = "🙂(\n)\n[\n]\n（\n）\n「\n」\n《\n》\n“\n”";
    CeDocument *doc = load(text, CE_FORMAT_TEXT);
    CeRevisionReport r = {0};
    assert(ce_writing_revision_check(doc, &r) && r.count == 12);
    for (size_t i = 0; i < 12; ++i) issue_on(&r, i, CE_REV_UNPAIRED_BRACKET, text, pairs[i]);
    ce_document_free(doc);
    doc = load("([)]", CE_FORMAT_TEXT);
    assert(ce_writing_revision_check(doc, &r) && r.count == 2);
    issue(&r, 0, CE_REV_UNPAIRED_BRACKET, 0, 1);
    issue(&r, 1, CE_REV_UNPAIRED_BRACKET, 2, 3);
    ce_writing_revision_free(&r); ce_document_free(doc);
}

static void paragraph_limits(void) {
    char text[4096] = "🙂\n";
    size_t start = strlen(text), at = start;
    for (size_t i = 0; i < 200; ++i) { memcpy(text + at, "one two ", 8); at += 8; }
    text[at] = 0;
    CeDocument *doc = load(text, CE_FORMAT_TEXT);
    CeRevisionReport r = {0};
    assert(ce_writing_revision_check(doc, &r) && !r.count);
    assert(ce_document_insert(doc, at, "end") && ce_writing_revision_check(doc, &r) && r.count == 1);
    issue(&r, 0, CE_REV_LONG_PARAGRAPH, start, at + 3);
    ce_document_free(doc);
    at = start;
    for (size_t i = 0; i < 160; ++i) {
        memcpy(text + at, "山水风花月", strlen("山水风花月")); at += strlen("山水风花月");
    }
    text[at] = 0;
    doc = load(text, CE_FORMAT_TEXT);
    assert(ce_writing_revision_check(doc, &r) && !r.count);
    assert(ce_document_insert(doc, at, "夜") && ce_writing_revision_check(doc, &r) && r.count == 1);
    issue(&r, 0, CE_REV_LONG_PARAGRAPH, start, at + strlen("夜"));
    assert(ce_writing_revision_check_with_limits(doc, 0, 0, &r) && !r.count);
    ce_document_free(doc);
    doc = load("<p>one <code>two three four</code> five</p><p>山川海</p>", CE_FORMAT_HTML);
    assert(ce_writing_revision_check_with_limits(doc, 2, 3, &r) && !r.count);
    assert(ce_writing_revision_check_with_limits(doc, 1, 2, &r) && r.count == 2);
    issue_on(&r, 0, CE_REV_LONG_PARAGRAPH, ce_document_text(doc), "one two three four five");
    issue_on(&r, 1, CE_REV_LONG_PARAGRAPH, ce_document_text(doc), "山川海");
    ce_writing_revision_free(&r); ce_document_free(doc);
}

static void bounds_and_ownership(void) {
    CeRevisionReport r = {0};
    CeDocument *doc = ce_document_new();
    assert(doc && ce_writing_revision_check(doc, &r) && !r.count && !r.truncated);
    assert(!ce_writing_revision_check(doc, NULL));
    char text[3 * CE_REV_MAX_ISSUES + 1];
    for (size_t i = 0; i < CE_REV_MAX_ISSUES; ++i) memcpy(text + 3*i, ".  ", 3);
    text[sizeof text - 1] = 0;
    assert(ce_document_insert(doc, 0, text));
    assert(ce_writing_revision_check(doc, &r) && r.count == CE_REV_MAX_ISSUES && !r.truncated);
    assert(ce_document_insert(doc, strlen(text), ".  "));
    assert(ce_writing_revision_check(doc, &r) && r.count == CE_REV_MAX_ISSUES && r.truncated);
    for (size_t i = 0; i < r.count; ++i) issue(&r, i, CE_REV_DOUBLE_SPACE, 3*i+1, 3*i+3);
    CeRevisionIssue *saved = r.items;
    assert(!ce_writing_revision_check(NULL, &r) && r.items == saved && r.truncated);
    ce_document_free(doc);
    /* Fail after allocating both a partial report and a bracket stack. */
    char *deep = malloc(65540);
    assert(deep); memset(deep, '(', 65539); deep[0] = deep[1] = ' '; deep[65539] = 0;
    doc = load(deep, CE_FORMAT_TEXT); free(deep);
    assert(!ce_writing_revision_check(doc, &r) && r.items == saved && r.count == CE_REV_MAX_ISSUES);
    ce_document_free(doc); ce_writing_revision_free(&r);
    assert(!r.items && !r.count && !r.truncated);
    ce_writing_revision_free(&r); ce_writing_revision_free(NULL);
}

static void allocation_failures(void) {
    CeDocument *doc = load("a  b", CE_FORMAT_TEXT);
    CeRevisionReport previous = {0}, complete = {0};
    assert(ce_writing_revision_check(doc, &previous) && previous.count == 1);
    CeRevisionIssue *saved = previous.items;
    char openers[41];
    memset(openers, '(', sizeof openers - 1); openers[sizeof openers - 1] = 0;
    assert(ce_document_insert(doc, 4, openers));
    uint64_t revision = ce_document_revision(doc);
    char *before = ce_document_export_json(doc);
    assert(before);
    fault_begin(0);
    assert(ce_writing_revision_check(doc, &complete) && complete.count == 41);
    size_t calls = fault_end();
    assert(calls > 2);
    ce_writing_revision_free(&complete);
    size_t live = fault_live, bytes = fault_bytes;
    for (size_t point = 1; point <= calls; ++point) {
        fault_begin(point);
        assert(!ce_writing_revision_check(doc, &previous));
        fault_end();
        assert(fault_live == live && fault_bytes == bytes);
        assert(previous.items == saved && previous.count == 1 && !previous.truncated);
        issue(&previous, 0, CE_REV_DOUBLE_SPACE, 1, 3);
        assert(ce_document_revision(doc) == revision && ce_document_can_undo(doc));
    }
    char *after = ce_document_export_json(doc);
    assert(after && !strcmp(before, after));
    free(before); free(after);
    assert(ce_writing_revision_check(doc, &previous) && previous.count == 41);
    assert(ce_document_undo(doc) && !strcmp(ce_document_text(doc), "a  b"));
    ce_writing_revision_free(&previous); ce_document_free(doc);
    assert(!fault_live && !fault_bytes);
    printf("Revision report and bracket stack retained state at %zu allocation failures\n", calls);
}

int main(void) {
    structure(); prose(); exclusions(); brackets(); paragraph_limits(); bounds_and_ownership();
    allocation_failures();
    puts("Offline revision checks passed");
    return 0;
}
