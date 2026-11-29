#include "writing_stats.h"
#include "writing_internal.h"
#include <stdbool.h>
#include <stdint.h>

uint32_t ce_writing_next_scalar(const char *source, size_t length, size_t *offset) {
    const unsigned char *text = (const unsigned char *)source;
    size_t at = *offset;
    uint32_t first = text[at], value;
    size_t count;
    if (first < 0x80) { *offset = at + 1; return first; }
    if (first >= 0xc2 && first <= 0xdf) { count = 2; value = first & 0x1f; }
    else if (first >= 0xe0 && first <= 0xef) { count = 3; value = first & 0x0f; }
    else if (first >= 0xf0 && first <= 0xf4) { count = 4; value = first & 7; }
    else { *offset = at + 1; return UINT32_MAX; }
    if (count > length - at) { *offset = at + 1; return UINT32_MAX; }
    for (size_t i = 1; i < count; ++i) {
        unsigned char byte = text[at + i];
        if ((byte & 0xc0) != 0x80) { *offset = at + 1; return UINT32_MAX; }
        value = (value << 6) | (byte & 0x3f);
    }
    if ((count == 3 && value < 0x800) || (count == 4 && value < 0x10000) ||
        (value >= 0xd800 && value <= 0xdfff) || value > 0x10ffff) {
        *offset = at + 1; return UINT32_MAX;
    }
    *offset = at + count;
    return value;
}

bool ce_writing_whitespace(uint32_t c) {
    return (c >= 9 && c <= 13) || c == 0x20 || c == 0x85 || c == 0xa0 ||
        c == 0x1680 || (c >= 0x2000 && c <= 0x200a) || c == 0x2028 ||
        c == 0x2029 || c == 0x202f || c == 0x205f || c == 0x3000;
}

static bool sentence_terminator(uint32_t c) {
    return c == '.' || c == '!' || c == '?' || c == ';' || c == 0x3002 ||
           c == 0xff01 || c == 0xff1f || c == 0xff1b || c == 0x2026;
}

static bool sentence_closer(uint32_t c) {
    switch (c) {
        case '"': case '\'': case ')': case ']': case '}':
        case 0x00bb: case 0x2019: case 0x201d: case 0x203a:
        case 0x3009: case 0x300b: case 0x300d: case 0x300f: case 0x3011:
        case 0x3015: case 0x3017: case 0x3019: case 0x301b:
        case 0xff09: case 0xff3d: case 0xff5d: return true;
        default: return false;
    }
}

bool ce_writing_sentence_range(const char *block, size_t length, size_t caret,
                               size_t *start, size_t *end) {
    if ((!block && length) || caret > length || !start || !end) return false;
    size_t first = 0, boundary = 0;
    bool ending = false;
    for (size_t at = 0; at < length;) {
        size_t pos = at;
        uint32_t c = ce_writing_next_scalar(block, length, &at);
        bool stop = sentence_terminator(c);
        if (ending) {
            if (stop || sentence_closer(c)) continue;
            boundary = pos;
            ending = false;
        }
        /* Defer the split until another sentence starts, so whitespace at
         * the end of the block stays with its final sentence. */
        if (boundary && !ce_writing_whitespace(c)) {
            if (caret < boundary) { *start = first; *end = boundary; return true; }
            first = boundary;
            boundary = 0;
        }
        ending = stop;
    }
    *start = first;
    *end = length;
    return true;
}

static bool format(uint32_t c) {
    return c == 0xad || c == 0x61c || c == 0x180e ||
        (c >= 0x200b && c <= 0x200f) || (c >= 0x202a && c <= 0x202e) ||
        (c >= 0x2060 && c <= 0x206f) || c == 0xfeff ||
        (c >= 0xfff9 && c <= 0xfffb) || c == 0xe0001 ||
        (c >= 0xe0020 && c <= 0xe007f);
}

static bool nonprinting(uint32_t c) {
    return c == UINT32_MAX || ce_writing_whitespace(c) || c < 0x20 ||
        (c >= 0x7f && c <= 0x9f) || c == 0xfffc;
}

bool ce_writing_visible(uint32_t c) {
    return !nonprinting(c) && !format(c);
}

bool ce_writing_combining(uint32_t c) {
    return (c >= 0x300 && c <= 0x36f) || (c >= 0x1ab0 && c <= 0x1aff) ||
        (c >= 0x1dc0 && c <= 0x1dff) || (c >= 0x20d0 && c <= 0x20ff) ||
        (c >= 0xfe00 && c <= 0xfe0f) || (c >= 0xfe20 && c <= 0xfe2f) ||
        (c >= 0xe0100 && c <= 0xe01ef);
}

bool ce_writing_cjk(uint32_t c) {
    return (c >= 0x3400 && c <= 0x4dbf) || (c >= 0x4e00 && c <= 0x9fff) ||
        (c >= 0xf900 && c <= 0xfaff) || (c >= 0x20000 && c <= 0x323af) ||
        (c >= 0x3041 && c <= 0x3096) || (c >= 0x30a1 && c <= 0x30fa) ||
        (c >= 0xff66 && c <= 0xff9d) || (c >= 0x1100 && c <= 0x11ff) ||
        (c >= 0x3131 && c <= 0x318e) || (c >= 0xa960 && c <= 0xa97c) ||
        (c >= 0xac00 && c <= 0xd7a3) || (c >= 0xd7b0 && c <= 0xd7fb);
}

bool ce_writing_separator(uint32_t c) {
    if (c < 0x80) return !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9'));
    return (c >= 0xa1 && c <= 0xbf && c != 0xaa && c != 0xb5 && c != 0xba) ||
        c == 0xd7 || c == 0xf7 || c == 0x37e || c == 0x387 ||
        (c >= 0x55a && c <= 0x55f) || c == 0x589 || c == 0x58a ||
        c == 0x5be || c == 0x5c0 || c == 0x5c3 || c == 0x5c6 ||
        (c >= 0x600 && c <= 0x605) || (c >= 0x609 && c <= 0x60d) ||
        c == 0x61b || c == 0x61e || c == 0x61f || (c >= 0x66a && c <= 0x66d) ||
        (c >= 0x2000 && c <= 0x206f) || (c >= 0x20a0 && c <= 0x20cf) ||
        (c >= 0x2100 && c <= 0x2bff) || (c >= 0x2e00 && c <= 0x303f) ||
        (c >= 0x3097 && c <= 0x30a0) || (c >= 0x30fb && c <= 0x30ff) ||
        (c >= 0xfe10 && c <= 0xfe1f) || (c >= 0xfe30 && c <= 0xfe6f) ||
        (c >= 0xff01 && c <= 0xff0f) || (c >= 0xff1a && c <= 0xff20) ||
        (c >= 0xff3b && c <= 0xff40) || (c >= 0xff5b && c <= 0xff65) ||
        (c >= 0xffe0 && c <= 0xffee) || (c >= 0x1f000 && c <= 0x1faff);
}

CeWritingStats ce_writing_stats(const char *text, size_t length) {
    CeWritingStats stats = {0};
    bool in_word = false, in_paragraph = false;
    if (!text) return stats;
    for (size_t at = 0; at < length;) {
        uint32_t c = ce_writing_next_scalar(text, length, &at);
        if (c == '\r' || c == '\n' || c == 0x2028 || c == 0x2029) in_paragraph = false;
        if (nonprinting(c)) {
            in_word = false; continue;
        }
        if (format(c)) continue;
        ++stats.characters;
        if (!in_paragraph) { ++stats.paragraphs; in_paragraph = true; }
        if (ce_writing_combining(c)) continue;
        if (ce_writing_cjk(c)) { ++stats.words; in_word = false; }
        else if (ce_writing_separator(c)) in_word = false;
        else { if (!in_word) ++stats.words; in_word = true; }
    }
    stats.reading_minutes = stats.words / 200 + (stats.words % 200 != 0);
    return stats;
}

static unsigned goal_percent(size_t current, size_t target) {
    size_t whole = current / target, remainder = current % target;
    if (whole >= 10) return 1000;
    /* Find floor(100 * remainder / target) without multiplying either count
     * by 100. The threshold is ceil(target * percent / 100). */
    unsigned low = 0, high = 100;
    while (high - low > 1) {
        unsigned mid = (low + high) / 2;
        size_t threshold = (target / 100) * mid + ((target % 100) * mid + 99) / 100;
        if (remainder >= threshold) low = mid;
        else high = mid;
    }
    return (unsigned)whole * 100 + low;
}

CeGoalProgress ce_writing_goal_progress(const CeWritingStats *stats, size_t target,
                                        CeGoalUnit unit, CeGoalMode mode,
                                        int64_t deadline_utc, int64_t now_utc) {
    CeGoalProgress p = {.target = target, .days_remaining = -1};
    if (deadline_utc > 0) {
        int64_t days = writing_utc_day(deadline_utc) - writing_utc_day(now_utc);
        p.days_remaining = days > 0 ? days : 0;
    }
    if (unit < CE_GOAL_UNIT_CHARS || unit > CE_GOAL_UNIT_MINUTES ||
        mode < CE_GOAL_MODE_AT_LEAST || mode > CE_GOAL_MODE_AT_MOST) return p;
    if (stats) {
        p.current = unit == CE_GOAL_UNIT_WORDS ? stats->words :
                    unit == CE_GOAL_UNIT_MINUTES ? stats->reading_minutes : stats->characters;
    }
    if (!target) return p;
    p.percent = goal_percent(p.current, target);
    size_t remaining = p.current < target ? target - p.current : 0;
    p.state = remaining ? CE_GOAL_STATE_IN_PROGRESS : CE_GOAL_STATE_MET;
    if (mode == CE_GOAL_MODE_AT_MOST) {
        p.state = p.current > target ? CE_GOAL_STATE_OVER_LIMIT : CE_GOAL_STATE_MET;
    } else if (mode == CE_GOAL_MODE_ABOUT) {
        size_t tolerance = target < 10 ? 1 : target / 10;
        if (p.current > target && p.current - target > tolerance) p.state = CE_GOAL_STATE_OVER_LIMIT;
        else if (remaining <= tolerance) p.state = CE_GOAL_STATE_MET;
    }
    if (p.days_remaining >= 0 && p.state == CE_GOAL_STATE_IN_PROGRESS) {
        uint64_t days = p.days_remaining ? (uint64_t)p.days_remaining : 1;
        p.daily_needed = (size_t)(remaining / days + (remaining % days != 0));
    }
    return p;
}
