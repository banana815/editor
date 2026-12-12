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


size_t ce_writing_characters(const char *text, size_t length) {
    if (!text) return 0;
    const unsigned char *bytes = (const unsigned char *)text;
    size_t count = 0;
    for (size_t at = 0; at < length;) {
        unsigned char lead = bytes[at];
        if (lead < 0x80) {
            count += lead > 0x20 && lead < 0x7f;
            ++at;
        } else if (lead >= 0xe4 && lead < 0xed && length - at >= 3 &&
                   (bytes[at+1] & 0xc0) == 0x80 && (bytes[at+2] & 0xc0) == 0x80) {
            /* U+4000..CFFF covers most Han and much of Hangul. Every scalar
             * in this range counts and has a canonical three-byte encoding. */
            ++count;
            at += 3;
        } else {
            uint32_t c = ce_writing_next_scalar((const char *)bytes, length, &at);
            if (ce_writing_visible(c)) ++count;
        }
    }
    return count;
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

static bool sentence_stop(uint32_t c) {
    return c == '.' || c == '!' || c == '?' || c == 0x2026 || c == 0x3002 ||
           c == 0xff01 || c == 0xff0e || c == 0xff1f || c == 0xff61;
}

static bool sentence_close(uint32_t c) {
    switch (c) {
        case '"': case '\'': case ')': case ']': case '}':
        case 0xbb: case 0x2019: case 0x201d: case 0x203a:
        case 0x3009: case 0x300b: case 0x300d: case 0x300f: case 0x3011:
        case 0x3015: case 0x3017: case 0x3019: case 0x301b:
        case 0xff09: case 0xff3d: case 0xff5d: case 0xff63:
            return true;
        default:
            return false;
    }
}

static bool ascii_letter(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static bool ascii_digit(unsigned char c) { return c >= '0' && c <= '9'; }

static bool sentence_word_is(const unsigned char *word, size_t n, const char *lower) {
    size_t i = 0;
    for (; i < n && lower[i]; i++) {
        unsigned char c = word[i];
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + ('a' - 'A'));
        if (c != (unsigned char)lower[i]) return false;
    }
    return i == n && !lower[i];
}

static bool internal_period(const unsigned char *s, size_t start, size_t dot, size_t end) {
    unsigned char before = dot == start ? 0 : s[dot - 1];
    unsigned char after = dot + 1 < end ? s[dot + 1] : 0;
    if (ascii_digit(after) || ((ascii_letter(before) || ascii_digit(before)) && ascii_letter(after))) return true;

    size_t word = dot;
    while (word > start && ascii_letter(s[word - 1])) --word;
    size_t n = dot - word;
    if (n == 1) {
        /* Dotted initials, e.g. i.e. or U.S., and a name such as J. Rivera. */
        if (word - start >= 2 && s[word - 1] == '.') {
            unsigned char initial = s[word - 2];
            if ((initial >= 'A' && initial <= 'Z' && before >= 'A' && before <= 'Z') ||
                (initial == 'e' && before == 'g') || (initial == 'i' && before == 'e') ||
                ((initial == 'a' || initial == 'p') && before == 'm')) return true;
        }
        size_t next = dot + 1;
        while (next < end && (s[next] == ' ' || s[next] == '\t')) ++next;
        return before >= 'A' && before <= 'Z' && next < end && s[next] >= 'A' && s[next] <= 'Z';
    }
    static const char *const abbreviations[] = {"mr","mrs","ms","dr","prof","st","sr","jr","vs"};
    for (size_t i = 0; i < sizeof abbreviations / sizeof *abbreviations; ++i)
        if (sentence_word_is(s + word,n,abbreviations[i])) return true;
    if (sentence_word_is(s + word,n,"etc") || sentence_word_is(s + word,n,"fig") ||
        sentence_word_is(s + word,n,"no")) {
        size_t next = dot + 1;
        while (next < end && (s[next] == ' ' || s[next] == '\t')) ++next;
        return next < end && (ascii_digit(s[next]) || (s[next] >= 'a' && s[next] <= 'z') ||
                              s[next] == ',' || s[next] == ';');
    }
    return false;
}

static bool url_continues(const unsigned char *s, size_t at, size_t end) {
    return at < end && (ascii_letter(s[at]) || ascii_digit(s[at]) || s[at] == '%' || s[at] == '/');
}

/* Start at a nearby unambiguous stop. The forward scan consumes its whole
 * punctuation/quote tail and clears URL state exactly as it does from the
 * paragraph start. Seeing body text between the stop and caret guarantees
 * this isn't the paragraph's final stop with only trailing space after it. */
static size_t sentence_scan_start(const unsigned char *s, size_t start, size_t end, size_t caret) {
    if (caret - start < 256) return start;
    /* Limit the extra work when a long paragraph has no sentence breaks. */
    size_t floor = caret - start > 4096 ? caret - 4096 : start;
    bool saw_body = false;
    for (size_t right = caret; right > floor;) {
        size_t pos = right - 1;
        while (pos > start && (s[pos] & 0xc0) == 0x80) --pos;
        size_t next = pos;
        uint32_t c = ce_writing_next_scalar((const char *)s,right,&next);
        if (sentence_stop(c)) {
            if (saw_body && !(c == '.' && internal_period(s,start,pos,end)) &&
                !((c == '?' || c == '!') && url_continues(s,right,end))) return pos;
        } else if (!sentence_close(c) && !ce_writing_whitespace(c)) {
            saw_body = true;
        }
        right = pos;
    }
    return start;
}

static bool sentence_span(const char *text, size_t start, size_t end, size_t caret,
                          size_t *first, size_t *last, bool trim) {
    if (!text || !first || !last || first == last || start > caret || caret > end) return false;
    const unsigned char *s = (const unsigned char *)text;
    if (caret < end && (s[caret] & 0xc0) == 0x80) return false;
    if (trim) {
        /* Exclude blank edges before scanning. Bytes removed here need no
         * further inspection, even for a long whitespace-only paragraph. */
        while (start < end) {
            size_t next = start;
            if (!ce_writing_whitespace(ce_writing_next_scalar((const char *)s,end,&next))) break;
            start = next;
        }
        if (start == end) return false;
        while (end > start) {
            size_t prev = end - 1;
            while (prev > start && (s[prev] & 0xc0) == 0x80) --prev;
            size_t next = prev;
            if (!ce_writing_whitespace(ce_writing_next_scalar((const char *)s,end,&next))) break;
            end = prev;
        }
        if (caret < start) caret = start;
        if (caret > end) caret = end;
    }
    size_t beginning = start, finish = end;
    bool url = false;
    for (size_t at = sentence_scan_start(s,start,end,caret); at < end;) {
        size_t pos = at;
        uint32_t c = ce_writing_next_scalar((const char *)s,end,&at);
        if (c == UINT32_MAX) return false;
        if (ce_writing_whitespace(c) || sentence_close(c)) url = false;
        if (c == ':' && end - at >= 2 && s[at] == '/' && s[at+1] == '/') url = true;
        if (c == '.' && pos - start >= 3 && sentence_word_is(s + pos - 3,3,"www")) url = true;
        if (!sentence_stop(c)) continue;
        if (c == '.' && internal_period(s,start,pos,end)) continue;
        if (url && (c == '?' || c == '!') && url_continues(s,at,end)) continue;

        /* A closing quote can itself be followed by punctuation, as in ！”。 */
        size_t boundary = at;
        while (at < end) {
            size_t next = at;
            uint32_t tail = ce_writing_next_scalar((const char *)s,end,&next);
            if (!sentence_stop(tail) && !sentence_close(tail)) break;
            at = boundary = next;
        }
        while (at < end) {
            size_t next = at;
            if (!ce_writing_whitespace(ce_writing_next_scalar((const char *)s,end,&next))) break;
            at = next;
        }
        if (at == end) break;
        if (caret < boundary) { finish = boundary; break; }
        beginning = trim ? at : boundary;
        url = false;
    }
    *first = beginning; *last = finish;
    return true;
}

bool ce_sentence_range(const char *text, size_t start, size_t end, size_t caret,
                       size_t *first, size_t *last) {
    return sentence_span(text, start, end, caret, first, last, false);
}

bool ce_sentence_selection(const char *text, size_t start, size_t end, size_t caret,
                           size_t *first, size_t *last) {
    return sentence_span(text, start, end, caret, first, last, true);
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
