#ifndef CE_WRITING_STATS_H
#define CE_WRITING_STATS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct CeWritingStats {
    size_t characters;
    size_t words;
    size_t paragraphs;
    size_t reading_minutes;
} CeWritingStats;

/* Statistics for a bounded UTF-8 buffer; pass text + start, end - start to
 * measure a selection. No allocation, mutation, locale or NUL terminator is
 * required. NULL, an empty buffer, or a whitespace-only buffer yields zero.
 *
 * characters counts Unicode scalars, not grapheme clusters: punctuation,
 * emoji and combining marks count, but Unicode whitespace, control/format
 * characters and the document's U+FFFC object placeholder do not.
 * words is a writing estimate: each Han, kana or Hangul scalar is one unit;
 * other runs separated by whitespace or common punctuation/symbol ranges
 * are one unit. Combining marks and joiners do not create extra words.
 * Emoji are symbols, not words. This is not linguistic word segmentation.
 * paragraphs counts nonempty lines (CR, LF, CRLF, U+2028 or U+2029); blank
 * lines and lines containing only excluded characters do not count.
 * reading_minutes is words / 200 rounded up, or zero when there are no words.
 * Malformed UTF-8 bytes, including a partial scalar at a selection boundary,
 * are skipped and separate words. All accesses stay within length bytes. */
CeWritingStats ce_writing_stats(const char *text, size_t length);
/* Same character count for callers that do not need word/paragraph metrics. */
size_t ce_writing_characters(const char *text, size_t length);

/* Find the sentence at a UTF-8 caret in a single known-valid paragraph span.
 * All offsets are absolute byte offsets into text. The half-open result
 * includes terminal punctuation and adjoining closing quotes/brackets.
 * Spaces between sentences belong to the next sentence. Trailing spaces and
 * a caret at end belong to the last sentence. An empty paragraph is [end,end).
 * ASCII dots within identifiers, decimals, initials and common abbreviations
 * are treated as internal punctuation. No allocation or NUL terminator needed.
 * Invalid arguments leave the two distinct output offsets unchanged. */
bool ce_sentence_range(const char *text, size_t start, size_t end, size_t caret,
                       size_t *first, size_t *last);

/* Select the same sentence for rewriting, excluding surrounding Unicode
 * whitespace. Empty or whitespace-only paragraphs and invalid arguments
 * return false and preserve the caller's two offsets. */
bool ce_sentence_selection(const char *text, size_t start, size_t end, size_t caret,
                           size_t *first, size_t *last);

/* All byte offsets are relative to one bounded UTF-8 block. Consecutive
 * terminators and closing quotes/brackets end the sentence together. The next
 * sentence owns the intervening space. At block end select the last sentence. */
bool ce_writing_sentence_range(const char *block, size_t length, size_t caret,
                               size_t *start, size_t *end);

typedef enum {
    CE_GOAL_UNIT_CHARS, CE_GOAL_UNIT_WORDS, CE_GOAL_UNIT_MINUTES
} CeGoalUnit;
typedef enum {
    CE_GOAL_MODE_AT_LEAST, CE_GOAL_MODE_ABOUT, CE_GOAL_MODE_AT_MOST
} CeGoalMode;
typedef enum {
    CE_GOAL_STATE_NONE, CE_GOAL_STATE_IN_PROGRESS, CE_GOAL_STATE_MET, CE_GOAL_STATE_OVER_LIMIT
} CeGoalState;
typedef struct {
    size_t current, target;
    unsigned percent;       /* Whole percent, capped at 1000. */
    CeGoalState state;
    int64_t days_remaining; /* UTC calendar days, -1 without a deadline. */
    size_t daily_needed;    /* Rounded up to reach the nominal target. */
} CeGoalProgress;

CeGoalProgress ce_writing_goal_progress(const CeWritingStats *stats, size_t target,
                                        CeGoalUnit unit, CeGoalMode mode,
                                        int64_t deadline_utc, int64_t now_utc);

#ifdef __cplusplus
}
#endif
#endif
