#ifndef CE_APP_ARTICLE_EXCERPT_H
#define CE_APP_ARTICLE_EXCERPT_H

enum { EXCERPT_ROWS=48, EXCERPT_TEXT_BYTES=240, EXCERPT_FILE_BYTES=16384 };
typedef struct {
    size_t file_key; /* listed file index plus one */
    uint64_t revision;
    bool live, synopsis;
    char text[EXCERPT_TEXT_BYTES];
} ArticleExcerpt;
typedef struct {
    ArticleExcerpt slots[EXCERPT_ROWS];
    /* Retain negative results even when their visible-row slot is reused. */
    size_t unavailable[128],next_unavailable;
    size_t first,end;
    uint64_t revision,settle_until;
    bool seen,complete;
} ArticleExcerpts;
#endif
