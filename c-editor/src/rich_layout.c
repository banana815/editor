#include "rich_layout.h"
#include "document_internal.h"
#include "text_raster.h"
#include "css_color.h"
#include "writing_store.h"
#include "citation_cache.h"
#include "bibliography_archive.h"
#include "cJSON.h"
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Layout uses SDL_ttf/HarfBuzz clusters, never one byte per glyph. Shaped runs
 * are re-shaped at their final line boundaries, then the same TTF_Text objects
 * supply rendering and hit geometry. */
typedef struct {
    TTF_Text *text;
    SDL_Texture *texture;
    SDL_FRect rect;
    SDL_Color background;
    bool highlighted, atom, italic;
    bool underline, strike, comment;
    bool checkbox, checked;
    SDL_Color foreground;
    float underline_y, strike_y;
    float cell_left, cell_width;
} Fragment;
typedef struct { size_t start, end; SDL_FRect rect; size_t row; } Cluster;
typedef struct {
    size_t start, end;
    SDL_FRect rect;
    Uint32 text_fragments;
    float ascent;
} Row;
typedef struct { size_t start, end; unsigned font; SDL_Color color, background; bool highlight; Uint8 wrap; float width, shift; bool strike, comment; } Unit;
enum { NO_MARKER, BULLET_MARKER, ORDERED_MARKER };
/* End of this block, before its optional separator cluster. All counts and
 * the bottom coordinate are cumulative, so an unchanged prefix can be
 * copied in three contiguous ranges without accumulating rounding errors. */
typedef struct {
    size_t fragments, clusters, rows, texture_bytes, citation_work;
    float top, bottom;
    uint64_t fonts_used[2];
    CeBlockKind kind;
    Uint16 depth; /* Document nesting is bounded at 128. */
    Uint8 marker;
    bool borrowed; /* Candidate only, until commit or rollback. */
    double ordinal;
} BlockLayout;
#define FONT_COUNT 128
#define CITATION_MAX_WORK ((size_t)1048576)
#define CITATION_MAX_FRAGMENTS ((size_t)131072)
#define CITATION_MAX_HEIGHT 10000000.0f
#ifndef MAX_TEXTURE_BYTES
#define MAX_TEXTURE_BYTES ((size_t)128 * 1024 * 1024)
#endif
/* Synthetic italic bitmap bearings in SDL_ttf 3.2.2 differ from its
 * renderer copy operations. Retain a small set of complete visible runs. */
#define ITALIC_CACHE_BYTES ((size_t)4 * 1024 * 1024)
#define ITALIC_KEY_BYTES ((size_t)256 * 1024)
#define NATURAL_RUN_LIMIT 1024
/* When a whole paragraph is replaced, the renderer can still use its warm
 * glyph atlas. Limit this optional reuse by the visible text submitted to
 * it. Shared text objects already require their own engine to stay alive. */
enum { ENGINE_REUSE_BYTES = 8192 };
typedef struct NaturalRun {
    struct NaturalRun *older,*newer,*chain;
    SDL_Texture *texture;
    Uint32 hash,generation;
    SDL_Color color;
    size_t bytes,length;
    uint64_t frame;
    char text[];
} NaturalRun;
typedef struct {
    SDL_Texture *texture;
    char *text;
    Uint32 generation;
    SDL_Color color;
    int scale;
    size_t bytes;
    uint64_t frame;
} ItalicRun;
typedef struct {
    ItalicRun runs[48];
    NaturalRun **buckets,*oldest,*newest;
    size_t bucket_count,natural_count,natural_bytes;
    size_t bytes,key_bytes,font_bytes;
    uint64_t frame;
    TTF_Font *font,*fallback;
    Uint32 generation;
    int scale, display_scale;
} ItalicCache;
struct CeRichLayout {
    SDL_Renderer *renderer;
    TTF_Font *base, *fallback, *fonts[FONT_COUNT], *fallbacks[FONT_COUNT];
    Uint32 base_generation,fallback_generation;
    const struct CeRichLayout *font_source;
    uint64_t block_fonts[2];
    TTF_TextEngine *engine;
    size_t engine_bytes;
    Fragment *fragments;
    size_t fragment_count, fragment_cap;
    Cluster *clusters;
    size_t cluster_count, cluster_cap;
    Row *rows;
    size_t row_count, row_cap;
    char *snapshot;
    CeJsonRange *block_json;
    BlockLayout *blocks;
    size_t block_count;
    size_t text_length, generation;
    size_t citation_work;
    size_t table_work;
    bool shaping_table;
    size_t texture_bytes;
    int max_texture_size;
    ItalicCache *italic;
    uint64_t citation_revision;
    bool controlled_citations, citation_source;
    CeRichImageSource images;
    float width, height, font_size, requested_size, line_height, marker_height;
    CeRichTheme theme;
    char error[256];
};
static const char *jstr(const cJSON *n, const char *key) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(n, key);
    return cJSON_IsString(v) ? v->valuestring : "";
}
static cJSON *jfield(const cJSON *n, const char *key) { return cJSON_GetObjectItemCaseSensitive(n,key); }
static char *dupstr(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p) memcpy(p,s,n);
    return p;
}
static bool reserve(void **p, size_t *cap, size_t count, size_t size) {
    if (count <= *cap) return true;
    size_t next = *cap ? *cap * 2 : 32;
    if (next < count) next = count;
    if (next > SIZE_MAX / size) return false;
    void *q = realloc(*p, next * size);
    if (!q) return false;
    *p=q; *cap=next;
    return true;
}
static bool error(CeRichLayout *l, const char *message) {
    snprintf(l->error,sizeof l->error,"%s",message && *message ? message : "Rich layout allocation failed");
    return false;
}
static bool color_eq(SDL_Color a, SDL_Color b) { return a.r==b.r && a.g==b.g && a.b==b.b && a.a==b.a; }
void ce_rich_layout_set_images(CeRichLayout *l,const CeRichImageSource *source) {
    if(!l) return;
    CeRichImageSource next={0}; if(source) next=*source;
    if(l->images.revision!=next.revision || l->images.context!=next.context || l->images.resolve!=next.resolve) {
        free(l->snapshot); l->snapshot=NULL;
    }
    l->images=next;
}
static bool theme_eq(const CeRichTheme *a, const CeRichTheme *b) {
    return a->line_spacing==b->line_spacing && color_eq(a->text,b->text) && color_eq(a->link,b->link) && color_eq(a->highlight,b->highlight) &&
        color_eq(a->selection,b->selection) && color_eq(a->atom_background,b->atom_background) && color_eq(a->atom_border,b->atom_border);
}
CeRichTheme ce_rich_theme_default(bool dark) {
    if (dark) return (CeRichTheme){{228,231,238,255},{112,171,255,255},{111,91,20,255},{63,101,164,160},{34,41,55,255},{82,98,123,255},0};
    return (CeRichTheme){{30,36,48,255},{31,95,198,255},{255,230,125,255},{99,156,235,120},{239,243,250,255},{155,174,203,255},0};
}
CeRichTheme ce_rich_theme_for_paper(unsigned theme) {
    static const CeRichTheme colors[] = {
        [CE_PAPER_THEME_WARM] = {{35,44,52,255},{31,95,158,255},{255,230,155,255},{115,168,204,120},{240,243,239,255},{150,169,162,255}},
        [CE_PAPER_THEME_PARCHMENT] = {{58,46,36,255},{133,76,33,255},{242,209,139,255},{195,151,96,130},{237,225,204,255},{169,147,115,255}},
        [CE_PAPER_THEME_SAGE] = {{31,49,40,255},{39,100,73,255},{215,228,157,255},{119,170,144,130},{223,234,225,255},{137,161,143,255}},
        [CE_PAPER_THEME_MIDNIGHT] = {{225,229,234,255},{145,193,243,255},{108,86,36,255},{77,113,165,170},{39,47,56,255},{108,125,144,255}}
    };
    return colors[theme < SDL_arraysize(colors) ? theme : CE_PAPER_THEME_WARM];
}
static SDL_Color css_color(const char *s, SDL_Color fallback) {
    if (!s || !*s) return fallback;
    if (!strcmp(s,"red")) return (SDL_Color){220,45,45,255};
    if (!strcmp(s,"yellow")) return (SDL_Color){255,230,125,255};
    if (!strcmp(s,"blue")) return (SDL_Color){45,85,220,255};
    if (!strcmp(s,"black")) return (SDL_Color){0,0,0,255};
    if (!strcmp(s,"white")) return (SDL_Color){255,255,255,255};
    if (!strcmp(s,"transparent")) return (SDL_Color){0,0,0,0};
    if (!strcmp(s,"green")) return (SDL_Color){0,128,0,255};
    if (!strcmp(s,"gray") || !strcmp(s,"grey")) return (SDL_Color){128,128,128,255};
    unsigned char v[4];
    if (!ce_css_color_channels(s,v)) return fallback;
    return (SDL_Color){v[0],v[1],v[2],v[3]};
}
static void free_fragment_range(CeRichLayout *l,size_t first,size_t end) {
    while(end>first) {
        Fragment *f=&l->fragments[--end];
        if(f->texture) SDL_DestroyTexture(f->texture);
        TTF_DestroyText(f->text);
    }
}
static void discard_fragments(CeRichLayout *l,size_t keep,size_t kept_texture_bytes) {
    free_fragment_range(l,keep,l->fragment_count);
    l->fragment_count=keep;
    l->texture_bytes=kept_texture_bytes;
}
static void release_italic_run(ItalicCache *cache,ItalicRun *run) {
    if(run->texture) SDL_DestroyTexture(run->texture);
    if(run->text) cache->key_bytes-=strlen(run->text)+1;
    free(run->text); cache->bytes-=run->bytes; *run=(ItalicRun){0};
}
static void unlink_natural(ItalicCache *cache,NaturalRun *run) {
    if(run->older) run->older->newer=run->newer; else cache->oldest=run->newer;
    if(run->newer) run->newer->older=run->older; else cache->newest=run->older;
}
static void touch_natural(ItalicCache *cache,NaturalRun *run) {
    run->older=cache->newest; run->newer=NULL;
    if(cache->newest) cache->newest->newer=run; else cache->oldest=run;
    cache->newest=run; run->frame=cache->frame;
}
static void evict_oldest_natural(ItalicCache *cache) {
    NaturalRun *run=cache->oldest;
    NaturalRun **link=&cache->buckets[run->hash&(cache->bucket_count-1)];
    while(*link!=run) link=&(*link)->chain;
    *link=run->chain; unlink_natural(cache,run);
    cache->bytes-=run->bytes; cache->natural_bytes-=run->bytes;
    cache->key_bytes-=run->length+1; --cache->natural_count;
    SDL_DestroyTexture(run->texture); free(run);
}
static void free_italic_cache(ItalicCache *cache) {
    if(!cache) return;
    while(cache->oldest) evict_oldest_natural(cache);
    free(cache->buckets);
    for(size_t i=0;i<SDL_arraysize(cache->runs);i++) release_italic_run(cache,&cache->runs[i]);
    if(cache->font) TTF_CloseFont(cache->font);
    if(cache->fallback) TTF_CloseFont(cache->fallback);
    free(cache);
}
static bool keep_glyph_atlas(const CeRichLayout *old,const CeRichLayout *next) {
    if(!old->engine || old->engine_bytes>=ENGINE_REUSE_BYTES) return false;
    /* SDL_ttf keys its glyph cache by font pointer. Discard it when a face
     * retires, even when the base font size happens to match. */
    for(size_t i=0;i<FONT_COUNT;i++)
        if(old->fonts[i] && old->fonts[i]!=next->fonts[i]) return false;
    return true;
}
static void clear(CeRichLayout *l,const CeRichLayout *keep) {
    discard_fragments(l,0,0);
    free_italic_cache(l->italic);
    for(size_t i=0;i<FONT_COUNT;i++) {
        if(l->fonts[i] && (!keep || l->fonts[i]!=keep->fonts[i])) TTF_CloseFont(l->fonts[i]);
        if(l->fallbacks[i] && (!keep || l->fallbacks[i]!=keep->fallbacks[i])) TTF_CloseFont(l->fallbacks[i]);
    }
    free(l->blocks); free(l->block_json);
    free(l->fragments); free(l->clusters); free(l->rows); free(l->snapshot);
    if(l->engine) TTF_DestroyRendererTextEngine(l->engine);
}
CeRichLayout *ce_rich_layout_create(SDL_Renderer *renderer, TTF_Font *font) {
    if(!renderer || !font) return NULL;
    CeRichLayout *l=calloc(1,sizeof *l);
    if(l) { l->renderer=renderer; l->base=font; l->theme=ce_rich_theme_default(false); l->line_height=1.55f; }
    return l;
}
void ce_rich_layout_destroy(CeRichLayout *l) { if(l) { clear(l,NULL); free(l); } }
void ce_rich_layout_set_fallback(CeRichLayout *l,TTF_Font *fallback) {
    if(l && l->fallback!=fallback) { l->fallback=fallback; free(l->snapshot); l->snapshot=NULL; }
}
void ce_rich_layout_set_font_size(CeRichLayout *l,float points) {
    if(l && isfinite(points) && points>=0) l->requested_size=points;
}
void ce_rich_layout_set_line_height(CeRichLayout *l,float multiplier) {
    if(!l || !isfinite(multiplier)) return;
    float height=SDL_clamp(multiplier,1.3f,2.0f);
    if(l->line_height!=height) {
        l->line_height=height;
        free(l->snapshot); l->snapshot=NULL;
    }
}
const char *ce_rich_layout_error(const CeRichLayout *l) { return l ? l->error : "No rich layout"; }
float ce_rich_layout_height(const CeRichLayout *l) { return l ? l->height:0; }
size_t ce_rich_layout_generation(const CeRichLayout *l) { return l ? l->generation:0; }
static TTF_Font *font_for(CeRichLayout *l,unsigned key) {
    if(key>=FONT_COUNT) return NULL;
    l->block_fonts[key/64]|=UINT64_C(1)<<(key%64);
    if(!l->fonts[key] && l->font_source && l->font_source->fonts[key]) {
        l->fonts[key]=l->font_source->fonts[key];
        l->fallbacks[key]=l->font_source->fallbacks[key];
    }
    if(!l->fonts[key]) {
        static const float scale[]={1,1.75f,1.48f,1.27f,1.12f,1.04f,1};
        bool reduced=key>=112;
        bool emoji=reduced?key>=120:key>=56;
        unsigned style_key=reduced?key%8:key%56;
        float factor=reduced?.72f:scale[style_key/8];
        TTF_Font *source=emoji && l->fallback?l->fallback:l->base;
        TTF_Font *secondary=emoji?l->base:l->fallback;
        TTF_Font *f=TTF_CopyFont(source);
        if(!f) return NULL;
        if(!TTF_SetFontSize(f,l->font_size*factor)) { TTF_CloseFont(f); return NULL; }
        unsigned bits=key%8;
        /* Decorations are drawn explicitly: this keeps underline placement
         * consistent across renderer text engines and derived font metrics. */
        TTF_SetFontStyle(f, ((bits&1)?TTF_STYLE_BOLD:0)|((bits&2)?TTF_STYLE_ITALIC:0));
        if(secondary) {
            TTF_Font *alternative=TTF_CopyFont(secondary);
            if(alternative) TTF_SetFontStyle(alternative,TTF_GetFontStyle(f));
            if(!alternative || !TTF_SetFontSize(alternative,l->font_size*factor) || !TTF_AddFallbackFont(f,alternative)) {
                if(alternative) TTF_CloseFont(alternative);
                TTF_CloseFont(f); return NULL;
            }
            l->fallbacks[key]=alternative;
        }
        l->fonts[key]=f;
    }
    return l->fonts[key];
}
static TTF_Text *colored_text(TTF_Font *f,const char *s,size_t n,SDL_Color color) {
    if(!f || n>INT_MAX) return NULL;
    /* Shaping needs no GPU atlas. Only stock fallback draws attach an engine. */
    TTF_Text *t=TTF_CreateText(NULL,f,s,n);
    if(t && !TTF_SetTextColor(t,color.r,color.g,color.b,color.a)) { TTF_DestroyText(t); return NULL; }
    return t;
}
static TTF_Text *make_text(CeRichLayout *l, unsigned key,const char *s,size_t n,SDL_Color color) {
    return colored_text(font_for(l,key),s,n,color);
}
static bool fragment(CeRichLayout *l,TTF_Text *t,SDL_FRect r,bool hi,SDL_Color bg,bool atom) {
    if (l->shaping_table && l->fragment_count>=CITATION_MAX_FRAGMENTS) {
        TTF_DestroyText(t); return error(l,"Table fragment limit exceeded");
    }
    bool italic=t && (TTF_GetFontStyle(TTF_GetTextFont(t))&TTF_STYLE_ITALIC);
    if(italic) {
        /* The blended surface uses the font's natural extents. Validate its
         * geometry while the edit is transactional, but rasterize only when
         * a visible line actually needs these pixels. */
        int w,h;
        if(!TTF_GetStringSize(TTF_GetTextFont(t),t->text,strlen(t->text),&w,&h) ||
           w<=0 || h<=0 || (float)w!=r.w || (float)h!=r.h ||
           (l->max_texture_size && (w>l->max_texture_size || h>l->max_texture_size)) ||
           (uint64_t)w*(uint64_t)h*4>MAX_TEXTURE_BYTES) {
            TTF_DestroyText(t);
            return error(l,"Italic surface metrics or texture budget do not match layout");
        }
    }
    if(!reserve((void**)&l->fragments,&l->fragment_cap,l->fragment_count+1,sizeof(Fragment))) {
        TTF_DestroyText(t); return false;
    }
    l->fragments[l->fragment_count++]=(Fragment){.text=t,.rect=r,.background=bg,.highlighted=hi,.atom=atom,.italic=italic};
    return true;
}
static bool cluster(CeRichLayout *l,size_t a,size_t b,SDL_FRect r,size_t row) {
    if(!reserve((void**)&l->clusters,&l->cluster_cap,l->cluster_count+1,sizeof(Cluster))) return false;
    l->clusters[l->cluster_count++]=(Cluster){a,b,r,row}; return true;
}
static bool row(CeRichLayout *l,size_t a,size_t b,SDL_FRect rect) {
    if(!reserve((void**)&l->rows,&l->row_cap,l->row_count+1,sizeof(Row))) return false;
    l->rows[l->row_count++]=(Row){.start=a,.end=b,.rect=rect}; return true;
}
static bool same_unit(const Unit *a,const Unit *b) {
    return a->font==b->font && a->shift==b->shift && color_eq(a->color,b->color) &&
        a->strike==b->strike && a->comment==b->comment &&
        a->highlight==b->highlight && color_eq(a->background,b->background);
}
bool ce_rich_layout_supports_text(const char *s) {
    if(!s) return false;
    while(*s) {
        Uint32 c=SDL_StepUTF8(&s,NULL);
        if((c>=0x590 && c<=0x8ff) || (c>=0xfb1d && c<=0xfdff) || (c>=0xfe70 && c<=0xfeff) ||
           (c>=0x10800 && c<=0x10fff) || (c>=0x1e800 && c<=0x1eeff) ||
           (c>=0x202a && c<=0x202e) || (c>=0x2066 && c<=0x2069) || c==0x200f || c==0x061c) return false;
    }
    return true;
}
/* Shape emoji sequences with the emoji font as primary. A generic fallback
 * chain can split a ZWJ sequence because the CJK font itself contains ZWJ. */
static bool emoji_cluster(const char *text,size_t length) {
    const char *end=text+length; bool emoji=false;
    while(text<end) {
        Uint32 cp=SDL_StepUTF8(&text,NULL);
        if(cp==0xfe0e) return false;
        if((cp>=0x1f000 && cp<=0x1faff) || (cp>=0x2600 && cp<=0x27bf) || cp==0xfe0f || cp==0x20e3) emoji=true;
    }
    return emoji;
}
enum { WRAP_SPACE=1, WRAP_CJK=2, WRAP_OPEN=4, WRAP_CLOSE=8 };

/* A small prose-specific subset of CJK break opportunities. The base scalar
 * classifies a shaped cluster; variation selectors and combining marks stay
 * attached. Curly quotes are also common within Latin text, so they constrain
 * a break without creating a preferred break of their own. */
static Uint8 wrap_class(const char *start,bool prose) {
    unsigned char lead=(unsigned char)*start;
    if(lead==' ' || lead=='\t') return WRAP_SPACE;
    if(!prose || lead<0x80) return 0;
    Uint32 cp=SDL_StepUTF8(&start,NULL);
    switch(cp) {
    case U'‘': case U'“': return WRAP_OPEN;
    case U'’': case U'”': return WRAP_CLOSE;
    case U'（': case U'［': case U'｛': case U'〈': case U'《':
    case U'「': case U'『': case U'【': case U'〔': case U'〖':
        return WRAP_CJK|WRAP_OPEN;
    case U'）': case U'］': case U'｝': case U'〉': case U'》':
    case U'」': case U'』': case U'】': case U'〕': case U'〗':
    case U'、': case U'。': case U'，': case U'．': case U'！':
    case U'？': case U'：': case U'；':
        return WRAP_CJK|WRAP_CLOSE;
    }
    if((cp>=0x3400 && cp<=0x4dbf) || (cp>=0x4e00 && cp<=0x9fff) ||
       (cp>=0xf900 && cp<=0xfaff) || (cp>=0x20000 && cp<=0x2fa1f) ||
       (cp>=0x30000 && cp<=0x3347f) || (cp>=0x3041 && cp<=0x30ff))
        return WRAP_CJK;
    return 0;
}
/* Shaping passes read in byte order. Step from the previous SDL cluster to
 * avoid measuring the string length and searching from scratch on every glyph.
 * Defer to the offset lookup for discontinuities or empty line markers. */
static bool read_cluster(TTF_Text *text,int offset,TTF_SubString *sub) {
    if(offset && TTF_GetNextTextSubString(text,sub,sub) && sub->offset==offset &&
       (sub->length>0 || (sub->flags&TTF_SUBSTRING_TEXT_END))) return true;
    return TTF_GetTextSubString(text,offset,sub);
}
/* A line may use an entire measured style run unchanged. Keep only a few
 * such shapes while wrapping this segment, independent of its total length. */
typedef struct { size_t start,end; TTF_Text *text; } MeasuredRun;
typedef struct { MeasuredRun runs[16]; size_t first,count,bytes; } SegmentShapes;
/* A font's glyph-position cache retains the largest buffers used by several
 * recent strings. A changing book-length segment must not fill every slot
 * on the drawing font. Very large measurements exceed the retained run
 * budget below, so their matching font can be released with the shape. */
static TTF_Text *measure_run(CeRichLayout *l,unsigned key,const char *s,size_t n,SDL_Color color,
                             TTF_Font **temporary) {
    TTF_Font *font=font_for(l,key);
    if(!font || n<=32768) return colored_text(font,s,n,color);
    *temporary=TTF_CopyFont(font);
    if(!*temporary || (l->fallbacks[key] && !TTF_AddFallbackFont(*temporary,l->fallbacks[key]))) return NULL;
    return colored_text(*temporary,s,n,color);
}
static void close_measurement_font(TTF_Font **font) {
    if(*font) { TTF_CloseFont(*font); *font=NULL; }
}
static void remember_shape(SegmentShapes *shapes,TTF_Text *text,size_t start,size_t end) {
    size_t bytes=end-start;
    if(shapes->count<SDL_arraysize(shapes->runs) && bytes<=8192-shapes->bytes) {
        shapes->runs[shapes->count++]=(MeasuredRun){start,end,text};
        shapes->bytes+=bytes;
    } else TTF_DestroyText(text);
}
static TTF_Text *line_shape(CeRichLayout *l,SegmentShapes *shapes,const char *s,const Unit *u,size_t end) {
    while(shapes->first<shapes->count && shapes->runs[shapes->first].start<=u->start) {
        MeasuredRun *run=&shapes->runs[shapes->first++];
        if(run->start==u->start && run->end==end) return run->text;
        TTF_DestroyText(run->text);
    }
    return make_text(l,u->font,s+u->start,end-u->start,u->color);
}
/* Cell runs have private byte offsets, used only while shaping a paragraph. */
typedef struct { const cJSON *next; size_t end; CeStyle style; bool header; } CellStyles;
static CeStyle cell_style(CellStyles *c,size_t at) {
    while (c->next && at>=c->end) {
        const cJSON *n=c->next;
        c->end+=!strcmp(jstr(n,"type"),"hardBreak") ? 1 : strlen(jstr(n,"text"));
        c->style=ce_document_node_style(n,NULL);
        if (c->header) c->style.marks|=CE_MARK_BOLD;
        c->next=n->next;
    }
    return c->style;
}
static bool build_units(CeRichLayout *l,const CeDocument *doc,const CeBlockInfo *b,const char *s,
                         size_t start,size_t end,Unit **out,size_t *count,SegmentShapes *shapes,CellStyles *cell) {
    *out=NULL; *count=0; size_t cap=0;
    if(start==end) return true; /* A zero SDL_ttf length would read the entire remaining string. */
    unsigned heading=b->kind==CE_BLOCK_HEADING ? (b->level>6?6:b->level):0;
    unsigned primary_font=heading*8+(heading?1:0);
    TTF_Font *temporary=NULL;
    TTF_Text *shape=measure_run(l,primary_font,s+start,end-start,l->theme.text,&temporary);
    if(!shape) goto bad;
    /* Preserve style boundaries in runs made entirely of spaces. */
    if(!cell && s[start]==' ' && strspn(shape->text," ")==end-start &&
       ce_document_style_at(doc,start).marks && !TTF_SetTextWrapWhitespaceVisible(shape,true)) goto bad;
    size_t at=start,style_end=start;
    Unit style={0};
    bool whole_primary=true;
    TTF_SubString sub;
    if(!TTF_GetTextSubString(shape,0,&sub)) goto bad;
    while(at<end) {
        if(sub.length<=0) goto bad;
        size_t next=start+(size_t)sub.offset+(size_t)sub.length;
        if(next<=at || next>end) goto bad;
        if(at>=style_end) {
            CeStyle st=cell ? cell_style(cell,at) : ce_document_style_run(doc,at,&style_end);
            unsigned flags=((st.marks&CE_MARK_BOLD)||heading?1:0)|((st.marks&CE_MARK_ITALIC)?2:0)|
                ((st.marks&(CE_MARK_UNDERLINE|CE_MARK_LINK|CE_MARK_FOOTNOTE))?4:0);
            SDL_Color color=st.marks&(CE_MARK_LINK|CE_MARK_FOOTNOTE)?l->theme.link:l->theme.text;
            if(st.marks&CE_MARK_COLOR) color=css_color(st.color,color);
            SDL_Color bg=css_color(st.highlight,l->theme.highlight);
            bool comment=(st.marks&CE_MARK_COMMENT)!=0;
            if(comment) {
                SDL_Color muted=l->theme.atom_border;
                color=(SDL_Color){(color.r+muted.r)/2,(color.g+muted.g)/2,(color.b+muted.b)/2,255};
                bg=muted; bg.a=56;
            } else if((st.marks&CE_MARK_CODE) && !(st.marks&CE_MARK_HIGHLIGHT)) {
                bg=l->theme.text; bg.a=22;
            }
            style=(Unit){.font=heading*8+flags,.color=color,.background=bg,
            .highlight=(st.marks&(CE_MARK_HIGHLIGHT|CE_MARK_CODE|CE_MARK_COMMENT))!=0,
            .strike=(st.marks&CE_MARK_STRIKE)!=0,.comment=comment};
        }
        Unit value=style;
        value.start=at; value.end=next;
        if(l->fallback && emoji_cluster(s+at,next-at)) value.font+=56;
        if(whole_primary && (value.font!=primary_font || (*count && !same_unit(*out,&value)))) whole_primary=false;
        int x=sub.rect.x;
        if((next<end || whole_primary) && !read_cluster(shape,(int)(next-start),&sub)) goto bad;
        if(whole_primary) {
            value.width=(float)(sub.rect.x-x);
            value.wrap=wrap_class(s+at,b->kind!=CE_BLOCK_CODE);
            if(value.width<0) whole_primary=false;
        }
        if(!reserve((void**)out,&cap,*count+1,sizeof(Unit))) goto bad;
        (*out)[(*count)++]=value;
        at=next;
    }
    if(whole_primary) {
        SDL_Color ink=(*out)[0].color;
        if(!color_eq(ink,l->theme.text) && !TTF_SetTextColor(shape,ink.r,ink.g,ink.b,ink.a)) goto bad;
        remember_shape(shapes,shape,start,end);
        close_measurement_font(&temporary);
        return true;
    }
    TTF_DestroyText(shape);
    close_measurement_font(&temporary);
    shape=NULL;
    /* Shape again with each actual derived font. Bold/italic can have different
     * ligature boundaries from the neutral run used to normalize mark edges. */
    Unit *measured=NULL; size_t measured_count=0,measured_cap=0;
    for(size_t i=0;i<*count;) {
        size_t j=i+1;
        while(j<*count && same_unit(&(*out)[i],&(*out)[j])) j++;
        Unit prototype=(*out)[i]; size_t run_end=(*out)[j-1].end;
        shape=measure_run(l,prototype.font,s+prototype.start,run_end-prototype.start,prototype.color,&temporary);
        if(!shape || !TTF_GetTextSubString(shape,0,&sub)) { free(measured); goto bad; }
        size_t at=prototype.start;
        while(at<run_end) {
            if(sub.length<=0) { free(measured); goto bad; }
            size_t end_at=prototype.start+(size_t)sub.offset+(size_t)sub.length;
            int x=sub.rect.x;
            if(end_at<=at || end_at>run_end || !read_cluster(shape,(int)(end_at-prototype.start),&sub)) { free(measured); goto bad; }
            Unit value=prototype; value.start=at; value.end=end_at;
            value.width=(float)(sub.rect.x-x);
            value.wrap=wrap_class(s+at,b->kind!=CE_BLOCK_CODE);
            if(value.width<0 || !reserve((void**)&measured,&measured_cap,measured_count+1,sizeof(Unit))) { free(measured); goto bad; }
            measured[measured_count++]=value;
            at=end_at;
        }
        remember_shape(shapes,shape,prototype.start,run_end); shape=NULL;
        close_measurement_font(&temporary);
        i=j;
    }
    free(*out); *out=measured; *count=measured_count;
    return true;
bad:
    if(shape) TTF_DestroyText(shape);
    close_measurement_font(&temporary);
    free(*out); *out=NULL; *count=0; return false;
}
static bool text_line(CeRichLayout *l,SegmentShapes *shapes,const char *s,Unit *u,size_t first,size_t end,
                       float indent,float available,const char *alignment,bool justify,
                       float *y,size_t empty_offset,unsigned empty_font,size_t *fits) {
    size_t fstart=l->fragment_count,cstart=l->cluster_count,row_index=l->row_count;
    size_t kept_texture_bytes=l->texture_bytes;
    float x=0,max_ascent=0,max_descent=0;
    for(size_t i=first;i<end;) {
        size_t j=i+1;
        while(j<end && same_unit(&u[i],&u[j]) && (!justify || s[u[j-1].end-1]!=' ')) j++;
        TTF_Text *t=line_shape(l,shapes,s,&u[i],u[j-1].end);
        /* Decorated whitespace needs advances even when a run has no ink. */
        if(t && (u[i].highlight || u[i].strike || (u[i].font&4)) &&
           !TTF_SetTextWrapWhitespaceVisible(t,true)) { TTF_DestroyText(t); return false; }
        if(!t) return false;
        int w,h;
        if(!TTF_GetTextSize(t,&w,&h)) { TTF_DestroyText(t); return false; }
        if(x+(float)w>available && end>first+1) {
            /* Ink-bound deltas can omit a leading bearing or padding at a
             * style boundary. Use the exact reshaped runs before committing
             * row geometry. A single over-wide cluster remains indivisible. */
            float excess=x+(float)w-available;
            size_t cut=j;
            while(cut>first+1 && excess>0) excess-=u[--cut].width;
            TTF_DestroyText(t);
            discard_fragments(l,fstart,kept_texture_bytes);
            l->cluster_count=cstart;
            *fits=cut;
            return true;
        }
        TTF_Font *font=font_for(l,u[i].font);
        float ascent=(float)TTF_GetFontAscent(font),descent=(float)h-ascent;
        if(ascent>max_ascent) max_ascent=ascent;
        if(descent>max_descent) max_descent=descent;
        if(!fragment(l,t,(SDL_FRect){x,ascent,(float)w,(float)h},u[i].highlight,u[i].background,false)) return false;
        Fragment *part=&l->fragments[l->fragment_count-1];
        part->underline=(u[i].font%8 & 4)!=0; part->foreground=u[i].color;
        part->underline_y=ascent+fmaxf(1,l->font_size*.07f);
        part->strike=u[i].strike; part->strike_y=ascent-TTF_GetFontSize(font)*.32f;
        part->comment=u[i].comment;
        size_t at=u[i].start;
        TTF_SubString sub;
        while(at<u[j-1].end) {
            if(!read_cluster(t,(int)(at-u[i].start),&sub) || sub.length<=0) return false;
            size_t next=u[i].start+(size_t)sub.offset+(size_t)sub.length;
            if(next<=at || next>u[j-1].end) return false;
            if(!cluster(l,at,next,(SDL_FRect){x+(float)sub.rect.x,ascent,(float)sub.rect.w,(float)h},row_index)) return false;
            at=next;
        }
        x+=(float)w;
        i=j;
    }
    if(first==end) {
        TTF_Font *font=font_for(l,empty_font);
        if(!font) return false;
        max_ascent=(float)TTF_GetFontAscent(font);
        max_descent=(float)TTF_GetFontHeight(font)-max_ascent;
    }
    /* Vary only the space below shaped ink. Cluster, row, caret and selection
     * geometry share this advance. Citations use their own CSL line spacing. */
    static const float leading_scale[]={.25f,1.0f,2.5f};
    float leading=fmaxf(3,l->font_size*.17f)*leading_scale[l->theme.line_spacing+1];
    float natural=max_ascent+max_descent;
    float height=ceilf(natural+leading*(l->line_height-1.0f)/0.55f);
    if (l->shaping_table && (!isfinite(height) || *y>CITATION_MAX_HEIGHT-height))
        return error(l,"Table height limit exceeded");
    float shift=0;
    if(!strcmp(alignment,"center")) shift=fmaxf(0,(available-x)/2);
    else if(!strcmp(alignment,"right")) shift=fmaxf(0,available-x);
    /* Justification expands inter-word spaces on wrapped, non-final lines.
     * CJK lines without spaces retain their shaped advances. */
    size_t spaces=0;
    if(justify && x<available)
        for(size_t i=cstart;i<l->cluster_count;i++)
            if(l->clusters[i].end==l->clusters[i].start+1 && s[l->clusters[i].start]==' ') spaces++;
    float stretch=spaces ? (available-x)/(float)spaces:0,extra=0;
    for(size_t i=fstart;i<l->fragment_count;i++) {
        Fragment *f=&l->fragments[i];
        f->rect.x+=indent+shift+extra;
        f->rect.y=*y+max_ascent-f->rect.y;
        if(stretch && f->text->text && *f->text->text && f->text->text[strlen(f->text->text)-1]==' ') extra+=stretch;
    }
    extra=0;
    for(size_t i=cstart;i<l->cluster_count;i++) {
        Cluster *c=&l->clusters[i];
        c->rect.x+=indent+shift+extra; c->rect.y=*y; c->rect.h=height;
        if(stretch && c->end==c->start+1 && s[c->start]==' ') { c->rect.w+=stretch; extra+=stretch; }
    }
    float line_width=spaces ? available:x;
    size_t a=first==end?empty_offset:u[first].start,b=first==end?empty_offset:u[end-1].end;
    if(first==end && !cluster(l,a,b,(SDL_FRect){indent+shift,*y,0,height},row_index)) return false;
    if(!row(l,a,b,(SDL_FRect){indent+shift,*y,line_width,height})) return false;
    /* Each text fragment consumes at least one byte of the SDL-sized row. */
    l->rows[row_index].text_fragments=(Uint32)(l->fragment_count-fstart);
    l->rows[row_index].ascent=max_ascent;
    *y+=height;
    return true;
}
static size_t line_end(const Unit *units,size_t first,size_t limit,size_t count) {
    if(limit==count) return limit;
    size_t allowed=0;
    for(size_t i=limit;i>first;i--) {
        Uint8 left=units[i-1].wrap,right=units[i].wrap;
        if((left&WRAP_OPEN) || (right&WRAP_CLOSE)) continue;
        if(!allowed) allowed=i;
        if((left&WRAP_SPACE) || (!(right&WRAP_SPACE) && ((left|right)&WRAP_CJK))) return i;
    }
    return allowed?allowed:limit;
}
#include "rich_line_reuse.inc"
static bool layout_segment(CeRichLayout *l,const CeDocument *doc,const CeBlockInfo *b,const char *s,
                            size_t start,size_t end,float indent,float *y,OldLines *old,float available,CellStyles *cell) {
    Unit *units=NULL; size_t count=0;
    SegmentShapes shapes={0};
    bool ok=build_units(l,doc,b,s,start,end,&units,&count,&shapes,cell);
    if(!ok) goto done;

    if(!count) {
        unsigned heading=b->kind==CE_BLOCK_HEADING ? (b->level>6?6:b->level):0;
        ok=text_line(l,&shapes,s,NULL,0,0,indent,available,b->alignment,false,y,start,heading*8+(heading?1:0),NULL);
        goto done;
    }
    size_t first=0;
    while(first<count) {
        size_t limit=first;
        float width=0;
        while(limit<count) {
            float next=width+units[limit].width;
            if(next>available && limit>first) break;
            width=next;
            limit++;
        }
        size_t end_unit;
        do {
            end_unit=line_end(units,first,limit,count);
            limit=end_unit;
            bool justify=!strcmp(b->alignment,"justify") && end_unit<count;
            bool copied=false;
            ok=!old || find_text_line(l,old,s,units,first,end_unit,indent,available,b->alignment,justify,y,&copied);
            if(ok && !copied)
                ok=text_line(l,&shapes,s,units,first,end_unit,indent,available,b->alignment,justify,y,start,0,&limit);
            if(!ok) goto done;
        } while(limit<end_unit);
        first=end_unit;
    }
done:
    while(shapes.first<shapes.count) TTF_DestroyText(shapes.runs[shapes.first++].text);
    free(units); return ok;
}
static bool append(char **s,const char *part) {
    size_t a=*s?strlen(*s):0,b=strlen(part);
    if(a>SIZE_MAX-b-1) return false;
    char *p=realloc(*s,a+b+1);
    if(!p) return false;
    memcpy(p+a,part,b+1); *s=p; return true;
}
static bool append_field(char **s,const cJSON *attrs,const char *field,const char *prefix) {
    const char *v=jstr(attrs,field);
    if(!*v) return true;
    return append(s,prefix) && append(s,v);
}
static char *atom_label(const cJSON *n) {
    const char *type=jstr(n,"type");
    cJSON *a=jfield(n,"attrs"); char *s=NULL;
    if(!strcmp(type,"zoteroCitationBlock")) {
        char number[64]="Citation"; cJSON *v=jfield(a,"endnoteNumber");
        if(cJSON_IsNumber(v)) snprintf(number,sizeof number,"Citation [%g]",v->valuedouble);
        if(!append(&s,number) || !append_field(&s,a,"author"," · ") || !append_field(&s,a,"year"," · ") ||
           !append_field(&s,a,"title","\n") || !append_field(&s,a,"page","\np. ") || !append_field(&s,a,"note","\n")) goto bad;
    } else if(!strcmp(type,"zoteroEndnoteSection")) {
        if(!append(&s,"References") || !append_field(&s,a,"style"," · ")) goto bad;
        cJSON *entries=cJSON_Parse(jstr(a,"entriesJson"));
        if(entries && cJSON_IsArray(entries)) {
            cJSON *entry;
            cJSON_ArrayForEach(entry,entries) {
                const char *html=jstr(entry,"entryHtml"),*title=jstr(entry,"title");
                char *text=NULL;
                if(*html) {
                    CeDocument *doc=ce_document_new(); char message[256];
                    if(doc && ce_document_import(doc,html,CE_FORMAT_HTML,message,sizeof message)) text=dupstr(ce_document_text(doc));
                    ce_document_free(doc);
                }
                const char *value=text?text:(*title?title:(*html?html:jstr(entry,"itemKey")));
                bool ok=append(&s,"\n") && append(&s,*value?value:"Reference");
                free(text);
                if(!ok) { cJSON_Delete(entries); goto bad; }
            }
        }
        cJSON_Delete(entries);
    } else {
        if(!append(&s,"Unsupported block: ") || !append(&s,type)) goto bad;
    }
    return s;
bad: free(s); return NULL;
}
/* Traverse containers only. The document index identifies each leaf, including
 * unknown legacy blocks and headings or rules placed directly in lists. */
static bool collect_markers(const CeDocument *doc,const cJSON *node,BlockLayout *blocks,size_t *index,
                            Uint8 marker,double ordinal,bool *used,unsigned depth) {
    if(depth>128) return false;
    if(node==ce_document_block_node(doc,*index)) {
        BlockLayout *block=&blocks[(*index)++];
        if(used && !*used) {
            block->marker=marker; block->ordinal=ordinal; *used=true;
        }
        return true;
    }
    const char *type=jstr(node,"type");
    bool ordered=!strcmp(type,"orderedList");
    cJSON *content=jfield(node,"content"),*child;
    if(ordered || !strcmp(type,"bulletList")) {
        cJSON *start=jfield(jfield(node,"attrs"),"start");
        double number=cJSON_IsNumber(start)?start->valuedouble:1;
        cJSON_ArrayForEach(child,content) {
            bool item_used=false;
            if(!collect_markers(doc,child,blocks,index,ordered?ORDERED_MARKER:BULLET_MARKER,
                                ordered?number++:0,&item_used,depth+1)) return false;
        }
    } else {
        cJSON_ArrayForEach(child,content)
            if(!collect_markers(doc,child,blocks,index,marker,ordinal,used,depth+1)) return false;
    }
    return true;
}
static void format_marker(const BlockLayout *block,char text[64]) {
    if(block->marker==ORDERED_MARKER) snprintf(text,64,"%.0f.",block->ordinal);
    else memcpy(text,"•",sizeof "•");
}
static bool layout_atom(CeRichLayout *l,const CeBlockInfo *b,const char *label,float indent,float *y) {
    if(!ce_rich_layout_supports_text(label)) return error(l,"Rich text bidirectional layout is not yet supported; keep the plain view for this document");
    TTF_Text *text=make_text(l,0,label,strlen(label),l->theme.text);
    if(!text) return false;
    float width=fmaxf(l->font_size,l->width-indent),padding=8;
    if(!TTF_SetTextWrapWidth(text,(int)fmaxf(1,width-padding*2))) { TTF_DestroyText(text); return false; }
    int w,h;
    if(!TTF_GetTextSize(text,&w,&h)) { TTF_DestroyText(text); return false; }
    SDL_FRect rect={indent,*y,width,(float)h+padding*2};
    if(!fragment(l,text,rect,false,l->theme.atom_background,true) ||
       !cluster(l,b->start,b->end,rect,l->row_count) || !row(l,b->start,b->end,rect)) return false;
    *y+=rect.h; return true;
}
static bool table_paragraph(CeRichLayout *l,const cJSON *p,bool header,const char *align,
                            float x,float width,float *y) {
    const cJSON *runs=jfield(p,"content"),*run;
    size_t n=0;
    if (l->table_work==CITATION_MAX_WORK) return error(l,"Table shaping budget exceeded");
    ++l->table_work;
    cJSON_ArrayForEach(run,runs) {
        size_t bytes=!strcmp(jstr(run,"type"),"hardBreak") ? 1 : strlen(jstr(run,"text"));
        if (bytes+1>CITATION_MAX_WORK-l->table_work) return error(l,"Table shaping budget exceeded");
        l->table_work+=bytes+1;
        n+=bytes;
    }
    char *text=malloc(n+1);
    if (!text) return false;
    size_t pos=0;
    cJSON_ArrayForEach(run,runs) {
        const char *s=!strcmp(jstr(run,"type"),"hardBreak") ? "\n" : jstr(run,"text");
        size_t len=strlen(s);
        memcpy(text+pos,s,len); pos+=len;
    }
    text[pos]=0;
    bool ok=ce_rich_layout_supports_text(text);
    if (!ok) error(l,"Table contains unsupported bidirectional text");
    const char *override=jstr(jfield(p,"attrs"),"textAlign");
    CeBlockInfo b={.kind=CE_BLOCK_PARAGRAPH,.alignment=*override ? override : align};
    CellStyles styles={.next=runs ? runs->child : NULL,.header=header};
    for (size_t start=0;ok && start<=n;) {
        size_t end=start+strcspn(text+start,"\r\n");
        size_t clusters=l->cluster_count, rows=l->row_count;
        ok=layout_segment(l,NULL,&b,text,start,end,x,y,NULL,width,&styles);
        /* Keep the shaped fragments. Only the outer table owns hit geometry. */
        l->cluster_count=clusters; l->row_count=rows;
        if (end==n) break;
        start=end+1+(text[end]=='\r' && text[end+1]=='\n');
    }
    free(text);
    return ok;
}
static bool layout_table(CeRichLayout *l,const CeBlockInfo *b,const cJSON *table,float indent,float *y) {
    const cJSON *rows=jfield(table,"content"),*tr,*td,*p;
    float top=*y, width=l->width-indent;
    int cols=cJSON_GetArraySize(jfield(rows->child,"content"));
    float column=width/(float)cols, pad=fminf(6,column*.12f);
    l->shaping_table=true;
    cJSON_ArrayForEach(tr,rows) {
        size_t borders[CE_TABLE_MAX_COLS],col=0;
        float height=0;
        cJSON_ArrayForEach(td,jfield(tr,"content")) {
            float x=indent+(float)col*column, bottom=*y+4;
            bool header=!strcmp(jstr(td,"type"),"tableHeader");
            borders[col++]=l->fragment_count;
            SDL_Color fill=header ? l->theme.atom_background : (SDL_Color){0};
            if (!fragment(l,NULL,(SDL_FRect){x,*y,column,0},false,fill,true)) return false;
            size_t first=l->fragment_count;
            cJSON_ArrayForEach(p,jfield(td,"content"))
                if (!table_paragraph(l,p,header,jstr(jfield(td,"attrs"),"textAlign"),
                                     x+pad,fmaxf(1,column-2*pad),&bottom)) return false;
            /* On a narrow screen a single glyph can exceed an entire column. */
            for (size_t i=first;i<l->fragment_count;++i) {
                Fragment *f=&l->fragments[i];
                if (f->rect.x+f->rect.w>x+column-pad) { f->cell_left=x; f->cell_width=column; }
            }
            height=fmaxf(height,bottom-*y+4);
        }
        if (*y>CITATION_MAX_HEIGHT-height) return error(l,"Table height limit exceeded");
        for (size_t i=0;i<col;++i) l->fragments[borders[i]].rect.h=height;
        *y+=height;
    }
    SDL_FRect rect={indent,top,width,*y-top};
    l->shaping_table=false;
    return cluster(l,b->start,b->end,rect,l->row_count) && row(l,b->start,b->end,rect);
}
static bool layout_image(CeRichLayout *l,const CeBlockInfo *b,const cJSON *image,float indent,float *y) {
    char problem[256]="图片不可用";
    SDL_Surface *surface=l->images.resolve?l->images.resolve(l->images.context,image,problem,sizeof problem):NULL;
    if(!surface) return layout_atom(l,b,problem,indent,y);
    if(surface->w<=0 || surface->h<=0 || (uint64_t)surface->w*(uint64_t)surface->h>16777216u ||
       (uint64_t)surface->w*(uint64_t)surface->h*4>MAX_TEXTURE_BYTES-l->texture_bytes) {
        SDL_DestroySurface(surface); return error(l,"Image texture budget exceeded");
    }
    float width=fminf((float)surface->w,fmaxf(1,l->width-indent));
    const cJSON *attrs=jfield(image,"attrs"),*requested=jfield(attrs,"width");
    if(cJSON_IsNumber(requested) && requested->valuedouble>0 && isfinite(requested->valuedouble))
        width=fminf(fmaxf(1,l->width-indent),(float)requested->valuedouble);
    float height=width*(float)surface->h/(float)surface->w;
    if(!isfinite(height) || height>CITATION_MAX_HEIGHT-*y) {
        SDL_DestroySurface(surface); return error(l,"Image layout height limit exceeded");
    }
    SDL_Texture *texture=SDL_CreateTextureFromSurface(l->renderer,surface);
    size_t bytes=(size_t)surface->w*(size_t)surface->h*4;
    SDL_DestroySurface(surface); if(!texture) return error(l,SDL_GetError());
    if(!reserve((void **)&l->fragments,&l->fragment_cap,l->fragment_count+1,sizeof(Fragment))) { SDL_DestroyTexture(texture); return false; }
    SDL_FRect rect={indent,*y,width,height};
    l->fragments[l->fragment_count++]=(Fragment){.texture=texture,.rect=rect}; l->texture_bytes+=bytes;
    *y+=height;
    const char *caption=jstr(attrs,"caption");
    if(*caption) {
        TTF_Text *text=make_text(l,0,caption,strlen(caption),l->theme.text); int w=0,h=0;
        if(!text || !TTF_SetTextWrapWidth(text,(int)fmaxf(1,width)) || !TTF_GetTextSize(text,&w,&h)) { TTF_DestroyText(text); return false; }
        if(!fragment(l,text,(SDL_FRect){indent,*y+4,(float)w,(float)h},false,(SDL_Color){0},false)) return false;
        *y+=h+4;
    }
    rect.h=*y-rect.y;
    return cluster(l,b->start,b->end,rect,l->row_count) && row(l,b->start,b->end,rect);
}
/* Citation cell coordinates are presentation-only. They deliberately do not
 * create document clusters: one citation/reference section remains one atom. */
typedef struct { char *text; Unit *units; size_t count; } CitationText;
static bool citation_tick(CeRichLayout *l) {
    if(l->citation_work==CITATION_MAX_WORK) return error(l,"Citation layout work limit exceeded");
    l->citation_work++; return true;
}
static bool citation_supported(const CeCslOutput *output) {
    if(!output) return false;
    for(size_t i=0;i<ce_csl_output_run_count(output);i++) {
        const CeCslOutputRun *run=ce_csl_output_run(output,i);
        if((run->format&(CE_CSL_SMALL_CAPS|CE_CSL_LIGHT|CE_CSL_OBLIQUE)) || !ce_rich_layout_supports_text(run->text)) return false;
    }
    return true;
}
static bool citation_cache_supported(const CeCitationCache *cache) {
    if(ce_citation_cache_kind(cache)==CE_CITATION_CACHE_CITATION)
        return citation_supported(ce_citation_cache_citation_output(cache));
    for(size_t i=0;i<ce_citation_cache_entry_count(cache);i++) {
        const CeCitationCacheEntry *entry=ce_citation_cache_entry(cache,i);
        for(size_t j=0;j<entry->row_count;j++) {
            const CeCitationCacheRow *r=&entry->rows[j];
            if(!citation_supported(r->body) || (r->left && !citation_supported(r->left))) return false;
        }
    }
    return true;
}
static void citation_text_free(CitationText *text) {
    free(text->text); free(text->units); memset(text,0,sizeof *text);
}
static bool citation_newline(const CitationText *text,size_t index) {
    return index<text->count && (text->text[text->units[index].start]=='\n' || text->text[text->units[index].start]=='\r');
}
static bool citation_text_build(CeRichLayout *l,const CeCslOutput *output,CitationText *out) {
    size_t length=ce_csl_output_text_bytes(output),at=0,capacity=0;
    CitationText t={0}; Unit *measured=NULL; size_t measured_count=0,measured_capacity=0;
    TTF_Text *shape=NULL;
    t.text=malloc(length+1);
    if(!t.text) goto bad;
    for(size_t i=0;i<ce_csl_output_run_count(output);i++) {
        const CeCslOutputRun *run=ce_csl_output_run(output,i);
        memcpy(t.text+at,run->text,run->byte_length); at+=run->byte_length;
    }
    t.text[length]=0;
    size_t ri=0,run_start=0;
    const CeCslOutputRun *run=ce_csl_output_run(output,0);
    at=0;
    while(at<length) {
        size_t line_end=at;
        while(line_end<length && t.text[line_end]!='\n' && t.text[line_end]!='\r') line_end++;
        size_t line_start=at;
        if(line_end>at) {
            shape=make_text(l,0,t.text+at,line_end-at,l->theme.text);
            if(!shape) goto bad;
            TTF_SubString sub;
            while(at<line_end) {
                if(!citation_tick(l) || !read_cluster(shape,(int)(at-line_start),&sub) || sub.length<=0) goto bad;
                size_t end=line_start+(size_t)sub.offset+(size_t)sub.length;
                if(end<=at || end>line_end) goto bad;
                while(run && run_start+run->byte_length<=at) { run_start+=run->byte_length; run=ce_csl_output_run(output,++ri); }
                if(!run) goto bad;
                unsigned flags=((run->format&CE_CSL_BOLD)?1u:0u)|((run->format&CE_CSL_ITALIC)?2u:0u)|
                    (((run->format&CE_CSL_UNDERLINE)||run->href)?4u:0u);
                bool reduced=(run->format&(CE_CSL_SUPERSCRIPT|CE_CSL_SUBSCRIPT))!=0;
                bool emoji=l->fallback && emoji_cluster(t.text+at,end-at);
                unsigned font=reduced?112+flags+(emoji?8:0):flags+(emoji?56:0);
                float shift=(run->format&CE_CSL_SUPERSCRIPT)?-.35f*l->font_size:
                    (run->format&CE_CSL_SUBSCRIPT)?.20f*l->font_size:0;
                if(!reserve((void**)&t.units,&capacity,t.count+1,sizeof(Unit))) goto bad;
                t.units[t.count++]=(Unit){.start=at,.end=end,.font=font,
                    .color=run->href?l->theme.link:l->theme.text,.shift=shift};
                at=end;
            }
            TTF_DestroyText(shape); shape=NULL;
        }
        if(at<length) {
            size_t end=at+1;
            if(t.text[at]=='\r' && end<length && t.text[end]=='\n') end++;
            if(!citation_tick(l) || !reserve((void**)&t.units,&capacity,t.count+1,sizeof(Unit))) goto bad;
            t.units[t.count++]=(Unit){.start=at,.end=end,.color=l->theme.text}; at=end;
        }
    }
    /* Re-shape each actual style/emoji run. Neutral shaping above keeps an
     * original combining/ZWJ cluster together even across a formatting edge. */
    for(size_t i=0;i<t.count;) {
        if(citation_newline(&t,i)) {
            if(!reserve((void**)&measured,&measured_capacity,measured_count+1,sizeof(Unit))) goto bad;
            measured[measured_count++]=t.units[i++]; continue;
        }
        size_t j=i+1;
        while(j<t.count && !citation_newline(&t,j) && same_unit(&t.units[i],&t.units[j])) j++;
        Unit prototype=t.units[i]; size_t end=t.units[j-1].end;
        shape=make_text(l,prototype.font,t.text+prototype.start,end-prototype.start,prototype.color);
        TTF_SubString sub;
        if(!shape || !TTF_GetTextSubString(shape,0,&sub)) goto bad;
        for(size_t p=prototype.start;p<end;) {
            if(!citation_tick(l) || sub.length<=0) goto bad;
            size_t next_at=prototype.start+(size_t)sub.offset+(size_t)sub.length;
            int x=sub.rect.x;
            if(next_at<=p || next_at>end || !read_cluster(shape,(int)(next_at-prototype.start),&sub)) goto bad;
            Unit u=prototype; u.start=p; u.end=next_at; u.width=(float)(sub.rect.x-x);
            if(u.width<0 || !reserve((void**)&measured,&measured_capacity,measured_count+1,sizeof(Unit))) goto bad;
            measured[measured_count++]=u; p=next_at;
        }
        TTF_DestroyText(shape); shape=NULL; i=j;
    }
    free(t.units); t.units=measured; t.count=measured_count; *out=t; return true;
bad:
    if(shape) TTF_DestroyText(shape);
    free(measured); citation_text_free(&t); return false;
}
static float citation_baseline(CeRichLayout *l) {
    TTF_Font *font=font_for(l,0);
    return font?ceilf((float)TTF_GetFontHeight(font)*l->line_height):0;
}
static bool citation_line_width(CeRichLayout *l,const CitationText *t,size_t begin,size_t end,float *width) {
    *width=0;
    for(size_t i=begin;i<end;) {
        size_t j=i+1;while(j<end && same_unit(&t->units[i],&t->units[j])) j++;
        const Unit *u=&t->units[i];size_t bytes=t->units[j-1].end-u->start;
        if(bytes>CITATION_MAX_WORK-l->citation_work) return error(l,"Citation layout measurement limit exceeded");
        l->citation_work+=bytes;
        TTF_Text *text=make_text(l,u->font,t->text+u->start,bytes,u->color);
        int w,h;
        if(!text) return false;
        bool ok=TTF_GetTextSize(text,&w,&h);TTF_DestroyText(text);
        if(!ok) return false;
        *width+=(float)w;i=j;
    }
    return true;
}
static bool citation_line(CeRichLayout *l,const CitationText *t,size_t begin,size_t end,
                          float x,float *y,uint32_t spacing) {
    size_t first_fragment=l->fragment_count;
    TTF_Font *base=font_for(l,0);
    if(!base) return false;
    float ascent=(float)TTF_GetFontAscent(base),descent=(float)TTF_GetFontHeight(base)-ascent;
    for(size_t i=begin;i<end;) {
        size_t j=i+1;
        while(j<end && same_unit(&t->units[i],&t->units[j])) j++;
        const Unit *u=&t->units[i];
        if(l->fragment_count>=CITATION_MAX_FRAGMENTS) return error(l,"Citation layout fragment limit exceeded");
        TTF_Text *text=make_text(l,u->font,t->text+u->start,t->units[j-1].end-u->start,u->color);
        if(!text) return false;
        int w,h;
        if(!TTF_GetTextSize(text,&w,&h)) { TTF_DestroyText(text); return false; }
        float a=(float)TTF_GetFontAscent(font_for(l,u->font));
        ascent=fmaxf(ascent,a-u->shift); descent=fmaxf(descent,(float)h-a+u->shift);
        if(!fragment(l,text,(SDL_FRect){x,a-u->shift,(float)w,(float)h},false,(SDL_Color){0},false)) return false;
        Fragment *f=&l->fragments[l->fragment_count-1];
        f->underline=(u->font%8&4)!=0; f->foreground=u->color;
        f->underline_y=a+fmaxf(1,l->font_size*.07f);
        x+=(float)w; i=j;
    }
    float natural=ascent+descent;
    float height=ceilf(natural*l->line_height)*(float)spacing;
    if(!isfinite(height) || *y>CITATION_MAX_HEIGHT-height) return error(l,"Citation layout height limit exceeded");
    float baseline=*y+(height-natural)*.5f+ascent;
    for(size_t i=first_fragment;i<l->fragment_count;i++) l->fragments[i].rect.y=baseline-l->fragments[i].rect.y;
    *y+=height; return true;
}
static bool citation_cell(CeRichLayout *l,const CeCslOutput *output,float x,float top,float width,
                          float first_indent,float continuation,uint32_t spacing,float *height) {
    CitationText text={0};
    if(!citation_text_build(l,output,&text)) return false;
    size_t first=0; float y=top; bool first_line=true,again=true;
    while(again) {
        float indent=first_line?first_indent:continuation;
        float available=fmaxf(1,width-indent),used=0; size_t end=first,word=first;
        while(end<text.count && !citation_newline(&text,end)) {
            if(used+text.units[end].width>available && end>first) break;
            used+=text.units[end].width; end++;
            unsigned char last=(unsigned char)text.text[text.units[end-1].end-1];
            if(last==' ' || last=='\t') word=end;
        }
        if(end<text.count && !citation_newline(&text,end) && word>first) end=word;
        /* Substring rectangles describe cluster ink bounds. Their differences
         * omit some run-edge padding that TTF_GetTextSize includes. Check the
         * exact pieces we will draw before accepting a line, especially across
         * many italic/normal/link boundaries. Never insert or trim whitespace. */
        float actual=0;
        if(!citation_line_width(l,&text,first,end,&actual)) { citation_text_free(&text); return false; }
        while(actual>available && end>first+1) {
            size_t cut=end-1,previous_word=first;
            for(size_t i=first+1;i<=cut;i++) {
                char last=text.text[text.units[i-1].end-1];
                if(last==' ' || last=='\t') previous_word=i;
            }
            end=previous_word>first?previous_word:cut;
            if(!citation_line_width(l,&text,first,end,&actual)) { citation_text_free(&text); return false; }
        }
        if(!citation_line(l,&text,first,end,x+indent,&y,spacing)) { citation_text_free(&text); return false; }
        bool newline=citation_newline(&text,end);
        first=end+(newline?1:0); first_line=false;
        again=first<text.count || (newline && first==text.count);
        if(newline && first==text.count) {
            if(!citation_line(l,&text,first,first,x+continuation,&y,spacing)) { citation_text_free(&text); return false; }
            again=false;
        }
    }
    *height=y-top; citation_text_free(&text); return true;
}
static bool citation_measure(CeRichLayout *l,const CeCslOutput *output,float *width) {
    CitationText text={0};
    if(!citation_text_build(l,output,&text)) return false;
    float maximum=0;
    for(size_t i=0;i<text.count;) {
        size_t end=i;while(end<text.count && !citation_newline(&text,end)) end++;
        float line=0;
        if(!citation_line_width(l,&text,i,end,&line)) { citation_text_free(&text); return false; }
        maximum=fmaxf(maximum,line);i=end+(end<text.count?1:0);
    }
    *width=maximum; citation_text_free(&text); return true;
}
static bool citation_placeholder(CeRichLayout *l,const CeBlockInfo *b,bool bibliography,
                                 CeRichCitationStatus status,float indent,float *y) {
    const char *message=status==CE_RICH_CITATION_STALE?
        (bibliography?"参考文献已过期，请重新同步":"引用已过期，请重新同步"):
        status==CE_RICH_CITATION_UNSUPPORTED?
        (bibliography?"此参考文献的格式暂不支持显示":"此引用的格式暂不支持显示"):
        (bibliography?"参考文献尚未生成":"引用尚未生成");
    return layout_atom(l,b,message,indent,y);
}
static bool archive_cell(CeRichLayout *l,const CeCslOutput *output,float x,float y,float width,float *height) {
    if(citation_supported(output)) return citation_cell(l,output,x,y,width,0,0,1,height);
    CeCslOutput *fallback=ce_csl_output_new(NULL,l->error,sizeof l->error);
    const char *text="旧存档文字方向暂不支持显示";
    bool ok=fallback && ce_csl_output_append(fallback,text,strlen(text),0,NULL,l->error,sizeof l->error) &&
        citation_cell(l,fallback,x,y,width,0,0,1,height);
    ce_csl_output_free(fallback); return ok;
}
static bool layout_archive(CeRichLayout *l,const CeBlockInfo *b,const cJSON *node,float indent,float *y) {
    CeBibliographyArchive *archive=NULL;
    if(!ce_bibliography_archive_decode(node,NULL,&archive,l->error,sizeof l->error)) return false;
    float top=*y,padding=8,width=fmaxf(l->font_size,l->width-indent),inside=fmaxf(1,width-padding*2);
    float x=indent+padding,cursor=top+padding,label=0,gap=l->font_size*.5f,h=0;
    CeCslOutput *caption=ce_csl_output_new(NULL,l->error,sizeof l->error);
    const char *title=ce_bibliography_archive_diagnostics(archive)?
        "参考文献（旧存档；部分格式按原文显示）":"参考文献（旧存档）";
    bool ok=caption && ce_csl_output_append(caption,title,strlen(title),CE_CSL_BOLD,NULL,l->error,sizeof l->error) &&
        citation_cell(l,caption,x,cursor,inside,0,0,1,&h);
    ce_csl_output_free(caption);
    if(!ok) goto done;
    cursor+=h+l->font_size*.4f;
    for(size_t i=0;i<ce_bibliography_archive_count(archive);i++) {
        const CeBibliographyArchiveEntry *entry=ce_bibliography_archive_entry(archive,i);
        if(entry->label) {
            float measured=0;
            if(!citation_measure(l,entry->label,&measured)) { ok=false; goto done; }
            label=fmaxf(label,measured);
        }
    }
    label=fminf(label,inside*.25f);
    for(size_t i=0;i<ce_bibliography_archive_count(archive);i++) {
        const CeBibliographyArchiveEntry *entry=ce_bibliography_archive_entry(archive,i);
        if(i) cursor+=l->font_size*.4f;
        float entry_top=cursor,label_height=0,gutter=entry->label?fminf(label+gap,inside*.45f):0;
        float body_width=fmaxf(1,inside-gutter),body_x=x+gutter;
        if(entry->label && !archive_cell(l,entry->label,x,cursor,fmaxf(1,label),&label_height)) { ok=false; goto done; }
        float inner_label=0;
        for(size_t j=0;j<entry->row_count;j++) if(entry->rows[j].left && citation_supported(entry->rows[j].left)) {
            float measured=0;
            if(!citation_measure(l,entry->rows[j].left,&measured)) { ok=false; goto done; }
            inner_label=fmaxf(inner_label,measured);
        }
        inner_label=fminf(inner_label,body_width*.35f);
        for(size_t j=0;j<entry->row_count;j++) {
            const CeBibliographyArchiveRow *r=&entry->rows[j]; float left_height=0;
            if(r->kind==CE_CSL_BIBLIOGRAPHY_TWO_COLUMNS) {
                float inner_gutter=fminf(inner_label+gap,body_width*.45f);
                ok=archive_cell(l,r->left,body_x,cursor,fmaxf(1,inner_label),&left_height) &&
                    archive_cell(l,r->body,body_x+inner_gutter,cursor,fmaxf(1,body_width-inner_gutter),&h);
            } else {
                float inset=r->kind==CE_CSL_BIBLIOGRAPHY_INDENT?fminf(2*l->font_size,body_width*.4f):0;
                ok=archive_cell(l,r->body,body_x+inset,cursor,fmaxf(1,body_width-inset),&h);
            }
            if(!ok) goto done;
            cursor+=fmaxf(h,left_height);
        }
        cursor=fmaxf(cursor,entry_top+label_height);
        if(!isfinite(cursor) || cursor>CITATION_MAX_HEIGHT) { ok=error(l,"Archive exceeds citation layout height limit"); goto done; }
    }
    {
        SDL_FRect bounds={indent,top,width,cursor-top+padding};
        if(l->fragment_count>=CITATION_MAX_FRAGMENTS) { ok=error(l,"Archive layout fragment limit exceeded"); goto done; }
        ok=fragment(l,NULL,bounds,false,l->theme.atom_background,true) &&
           cluster(l,b->start,b->end,bounds,l->row_count) && row(l,b->start,b->end,bounds);
        if(ok) *y=top+bounds.h;
    }
done:
    ce_bibliography_archive_free(archive); return ok;
}
static bool layout_citation(CeRichLayout *l,const CeBlockInfo *b,const cJSON *node,
                            const CeRichCitationSource *source,float indent,float *y) {
    bool bibliography=!strcmp(jstr(node,"type"),"zoteroEndnoteSection");
    const CeCitationCache *cache=NULL;
    CeRichCitationStatus status=source?source->resolve(source->context,node,&cache,l->error,sizeof l->error):CE_RICH_CITATION_ABSENT;
    if(status==CE_RICH_CITATION_ERROR) return *l->error?false:error(l,"Unable to resolve citation display");
    if(status<CE_RICH_CITATION_ABSENT || status>CE_RICH_CITATION_ARCHIVED) return error(l,"Invalid citation display status");
    l->error[0]=0;
    if(status==CE_RICH_CITATION_ARCHIVED) {
        if(cache || !bibliography || !ce_bibliography_archive_eligible(node)) return error(l,"Invalid archived bibliography display source");
        return layout_archive(l,b,node,indent,y);
    }
    if(status!=CE_RICH_CITATION_VALID) return citation_placeholder(l,b,bibliography,status,indent,y);
    if(!cache || ce_citation_cache_kind(cache)!=(bibliography?CE_CITATION_CACHE_BIBLIOGRAPHY:CE_CITATION_CACHE_CITATION))
        return error(l,"Citation display cache has the wrong kind");
    if(!citation_cache_supported(cache)) return citation_placeholder(l,b,bibliography,CE_RICH_CITATION_UNSUPPORTED,indent,y);
    float top=*y,padding=8,width=fmaxf(l->font_size,l->width-indent),inside=fmaxf(1,width-padding*2);
    float x=indent+padding,cursor=top+padding,em=l->font_size;
    if(!bibliography) {
        float h;
        if(!citation_cell(l,ce_citation_cache_citation_output(cache),x,cursor,inside,0,0,1,&h)) return false;
        cursor+=h;
        /* The user's excerpt is separate from the processor's citation. It is
         * plain text, never reparsed as field markup or included in CSL output. */
        const char *note=jstr(jfield(node,"attrs"),"note");
        if(*note) {
            CeCslOutput *excerpt=ce_csl_output_new(NULL,l->error,sizeof l->error);
            bool ok=excerpt && ce_csl_output_append(excerpt,"摘录：",strlen("摘录："),0,NULL,l->error,sizeof l->error) &&
                ce_csl_output_append(excerpt,note,strlen(note),0,NULL,l->error,sizeof l->error);
            if(ok && !citation_supported(excerpt)) {
                ce_csl_output_free(excerpt); excerpt=ce_csl_output_new(NULL,l->error,sizeof l->error);
                const char *message="摘录文字方向暂不支持显示";
                ok=excerpt && ce_csl_output_append(excerpt,message,strlen(message),0,NULL,l->error,sizeof l->error);
            }
            if(ok) {
                cursor+=em*.3f;
                ok=citation_cell(l,excerpt,x,cursor,inside,0,0,1,&h);
                if(ok) cursor+=h;
            }
            ce_csl_output_free(excerpt);
            if(!ok) return false;
        }
    } else {
        const CeCslBibliographyOptions *options=ce_citation_cache_bibliography_options(cache);
        if(!options) return error(l,"Missing bibliography layout options");
        float label=0,gap=.5f*em;
        for(size_t i=0;i<ce_citation_cache_entry_count(cache);i++) {
            const CeCitationCacheEntry *entry=ce_citation_cache_entry(cache,i);
            if(!entry->visible) continue;
            for(size_t j=0;j<entry->row_count;j++) if(entry->rows[j].left) {
                float measured;
                if(!citation_measure(l,entry->rows[j].left,&measured)) return false;
                label=fmaxf(label,measured);
            }
        }
        /* Narrow viewports wrap labels inside one shared column. Margin mode
         * reserves its gutter inside the atom's bounds, keeping labels visible. */
        label=fminf(label,fmaxf(1,(inside-gap)*.45f));
        float gutter=label+gap;
        bool emitted=false;
        for(size_t i=0;i<ce_citation_cache_entry_count(cache);i++) {
            const CeCitationCacheEntry *entry=ce_citation_cache_entry(cache,i);
            if(!entry->visible) continue;
            if(emitted) cursor+=citation_baseline(l)*(float)options->line_spacing*(float)options->entry_spacing;
            if(!isfinite(cursor) || cursor>CITATION_MAX_HEIGHT) return error(l,"Bibliography spacing exceeds layout limit");
            for(size_t j=0;j<entry->row_count;j++) {
                const CeCitationCacheRow *r=&entry->rows[j]; float h=0,left_h=0;
                if(r->kind==CE_CSL_BIBLIOGRAPHY_TWO_COLUMNS) {
                    if(!citation_cell(l,r->left,x,cursor,fmaxf(1,label),0,0,options->line_spacing,&left_h) ||
                       !citation_cell(l,r->body,x+gutter,cursor,fmaxf(1,inside-gutter),0,0,options->line_spacing,&h)) return false;
                } else {
                    float inset=r->kind==CE_CSL_BIBLIOGRAPHY_INDENT?2*em:0;
                    float continued=options->hanging_indent?fminf(2*em,inside*.5f):0;
                    /* A margin layout's full-width blocks align with its body. */
                    if(options->alignment==CE_CSL_BIBLIOGRAPHY_ALIGN_MARGIN) inset+=gutter;
                    if(!citation_cell(l,r->body,x+inset,cursor,fmaxf(1,inside-inset),0,continued,options->line_spacing,&h)) return false;
                }
                cursor+=fmaxf(h,left_h);
            }
            emitted=true;
        }
        if(!emitted) cursor+=citation_baseline(l);
    }
    SDL_FRect bounds={indent,top,width,cursor-top+padding};
    if(l->fragment_count>=CITATION_MAX_FRAGMENTS) return error(l,"Citation layout fragment limit exceeded");
    if(!fragment(l,NULL,bounds,false,l->theme.atom_background,true) ||
       !cluster(l,b->start,b->end,bounds,l->row_count) || !row(l,b->start,b->end,bounds)) return false;
    *y=top+bounds.h; return true;
}

/* A gap belongs to the boundary between blocks. It leaves the rows of a
 * wrapped paragraph, a code block or a formatted bibliography untouched. */
static float block_gap(const CeBlockInfo *above,const CeBlockInfo *below,float em) {
    if(above->depth && below->depth) return em*.12f;
    if(below->kind==CE_BLOCK_HEADING) {
        if(above->kind==CE_BLOCK_HEADING && below->level>above->level) return em*.4f;
        return below->level<=2?em:em*.75f;
    }
    if(above->kind==CE_BLOCK_HEADING) return em*.25f;
    return em*.5f;
}
static bool citation_kind(CeBlockKind kind) {
    return kind==CE_BLOCK_CITATION || kind==CE_BLOCK_ENDNOTES;
}
/* Resolve callbacks borrow an isolated node from the update's snapshot.
 * Parse only the atom being resolved, then release it after shaping its
 * caption or excerpt. Local legacy labels can read the document's block. */
static bool layout_document_atom(CeRichLayout *l,const CeDocument *doc,size_t index,const CeBlockInfo *b,
                                 bool controlled,const CeRichCitationSource *source,float indent,float *y) {
    bool image=b->kind==CE_BLOCK_IMAGE;
    bool citation=controlled && citation_kind(b->kind);
    const cJSON *node=ce_document_block_node(doc,index);
    cJSON *owned=NULL;
    if((image && l->images.resolve) || (citation && source)) {
        CeJsonRange range=l->block_json[index];
        owned=cJSON_ParseWithLength(l->snapshot+range.start,range.end-range.start);
        if(!owned) return error(l,"Unable to copy rich layout atom");
        node=owned;
    }
    bool ok;
    if(image) ok=layout_image(l,b,node,indent,y);
    else if(citation) ok=layout_citation(l,b,node,source,indent,y);
    else {
        char *label=atom_label(node);
        ok=label && layout_atom(l,b,label,indent,y);
        free(label);
    }
    cJSON_Delete(owned);
    return ok;
}
static bool has_list_blocks(const CeDocument *doc,size_t count) {
    for(size_t i=0;i<count;i++) {
        CeBlockInfo block;
        if(!ce_document_block_info(doc,i,&block) || block.depth) return true;
    }
    return false;
}
static bool same_block(const CeRichLayout *old,const CeRichLayout *next,size_t from,size_t to,
                       const CeBlockInfo *b) {
    const BlockLayout *stored=&old->blocks[from],*current=&next->blocks[to];
    /* Task state lives on the parent item. Tables have private cell geometry. */
    if(b->kind==CE_BLOCK_TASK || b->kind==CE_BLOCK_TABLE) return false;
    if(b->kind!=stored->kind || b->depth!=stored->depth || current->marker!=stored->marker) return false;
    if(current->marker==ORDERED_MARKER && memcmp(&current->ordinal,&stored->ordinal,sizeof current->ordinal)) {
        /* Legacy starts can be fractional or signed zero. Compare the actual
         * labels if the numbers changed but might round to the same text. */
        char left[64],right[64];
        format_marker(current,left); format_marker(stored,right);
        if(strcmp(left,right)) return false;
    }
    CeJsonRange left=old->block_json[from],right=next->block_json[to];
    size_t bytes=left.end-left.start;
    return bytes==right.end-right.start && !memcmp(old->snapshot+left.start,next->snapshot+right.start,bytes);
}
/* The caller keeps the old text objects and textures alive until the entire
 * candidate succeeds. Offsets and row indices belong to the new snapshot. */
static bool copy_layout_blocks(CeRichLayout *next,const CeRichLayout *old,
                               size_t from,size_t to,size_t count,size_t text_start) {
    BlockLayout zero={0};
    const BlockLayout *before=from?&old->blocks[from-1]:&zero;
    const BlockLayout *end=&old->blocks[from+count-1];
    size_t cluster_start=before->clusters+(from!=0);
    size_t fragments=end->fragments-before->fragments, rows=end->rows-before->rows;
    size_t clusters=end->clusters-cluster_start, bytes=end->texture_bytes-before->texture_bytes;
    if(bytes>MAX_TEXTURE_BYTES-next->texture_bytes) return error(next,"Rich layout texture budget exceeded");
    if(!reserve((void **)&next->clusters,&next->cluster_cap,next->cluster_count+clusters,sizeof(Cluster)) ||
       !reserve((void **)&next->rows,&next->row_cap,next->row_count+rows,sizeof(Row)) ||
       !reserve((void **)&next->fragments,&next->fragment_cap,next->fragment_count+fragments,sizeof(Fragment))) return false;

    if(fragments) memcpy(next->fragments+next->fragment_count,old->fragments+before->fragments,fragments*sizeof(Fragment));
    memcpy(next->rows+next->row_count,old->rows+before->rows,rows*sizeof(Row));
    memcpy(next->clusters+next->cluster_count,old->clusters+cluster_start,clusters*sizeof(Cluster));
    size_t old_start=old->rows[before->rows].start;
    if(text_start!=old_start) {
        for(size_t i=0;i<rows;i++) {
            Row *r=&next->rows[next->row_count+i];
            r->start=text_start+(r->start-old_start);
            r->end=text_start+(r->end-old_start);
        }
    }
    if(text_start!=old_start || next->row_count!=before->rows) {
        for(size_t i=0;i<clusters;i++) {
            Cluster *c=&next->clusters[next->cluster_count+i];
            c->start=text_start+(c->start-old_start);
            c->end=text_start+(c->end-old_start);
            c->row=next->row_count+(c->row-before->rows);
        }
    }

    uint64_t fonts[2]={0};
    for(size_t i=0;i<count;i++) {
        BlockLayout record=old->blocks[from+i];
        record.rows=next->row_count+(record.rows-before->rows);
        record.clusters=next->cluster_count+(record.clusters-cluster_start);
        record.fragments=next->fragment_count+(record.fragments-before->fragments);
        record.texture_bytes=next->texture_bytes+(record.texture_bytes-before->texture_bytes);
        record.citation_work=next->citation_work+(record.citation_work-before->citation_work);
        record.borrowed=true;
        fonts[0]|=record.fonts_used[0]; fonts[1]|=record.fonts_used[1];
        next->blocks[to+i]=record;
    }
    for(size_t i=0;i<FONT_COUNT;i++) {
        if(!(fonts[i/64]&(UINT64_C(1)<<(i%64)))) continue;
        next->fonts[i]=old->fonts[i]; next->fallbacks[i]=old->fallbacks[i];
    }
    next->cluster_count+=clusters; next->row_count+=rows; next->fragment_count+=fragments;
    next->texture_bytes+=bytes; next->citation_work+=end->citation_work-before->citation_work;
    return true;
}
/* Replay the original float additions, including fractional gaps across
 * precision boundaries. Translating absolute coordinates by one delta can
 * accumulate different row positions than a fresh layout of the same text. */
static bool reposition_blocks(CeRichLayout *l,const CeDocument *doc,size_t first,size_t limit,float top) {
    size_t row_index=first?l->blocks[first-1].rows:0;
    size_t fragment_index=first?l->blocks[first-1].fragments:0;
    size_t cluster_index=first?l->blocks[first-1].clusters+1:0;
    CeBlockInfo previous={0};
    for(size_t i=first;i<limit;i++) {
        BlockLayout *block=&l->blocks[i];
        CeBlockInfo b;
        if(!ce_document_block_info(doc,i,&b)) return false;
        if(i!=first) top+=block_gap(&previous,&b,l->font_size);
        if(top==block->top) break;
        previous=b;
        float y=top;
        size_t ink_end=block->fragments-(block->marker!=NO_MARKER);
        if(b.kind==CE_BLOCK_IMAGE || citation_kind(b.kind) ||
           b.kind==CE_BLOCK_UNKNOWN || b.kind==CE_BLOCK_RULE) {
            /* A source-controlled citation is always resolved on a changed
             * snapshot. Reusable citation rows contain a single local label. */
            Row *r=&l->rows[row_index++];
            Fragment *f=&l->fragments[fragment_index++];
            r->rect.y=y;
            if(f->texture) {
                if(f->rect.h>CITATION_MAX_HEIGHT-y) return error(l,"Image layout height limit exceeded");
                f->rect.y=y;
                y+=f->rect.h;
                if(fragment_index<ink_end) {
                    Fragment *caption=&l->fragments[fragment_index++];
                    int h;
                    if(!TTF_GetTextSize(caption->text,NULL,&h)) return false;
                    caption->rect.y=y+4;
                    y+=h+4;
                }
                r->rect.h=y-top;
            } else {
                f->rect.y=b.kind==CE_BLOCK_RULE?y+l->font_size*.5f:y;
                y+=r->rect.h;
            }
        } else {
            while(row_index<block->rows) {
                Row *r=&l->rows[row_index++];
                r->rect.y=y;
                for(Uint32 j=0;j<r->text_fragments;j++) {
                    Fragment *f=&l->fragments[fragment_index++];
                    f->rect.y=y+r->ascent-(float)TTF_GetFontAscent(TTF_GetTextFont(f->text));
                }
                y+=r->rect.h;
            }
        }
        if(block->marker) l->fragments[fragment_index++].rect.y=top;
        if(b.kind==CE_BLOCK_QUOTE || b.kind==CE_BLOCK_CODE) {
            SDL_FRect *decoration=&l->fragments[fragment_index++].rect;
            decoration->y=top; decoration->h=y-top;
        }
        size_t end=block->clusters+(i+1<limit);
        while(cluster_index<end) {
            Cluster *c=&l->clusters[cluster_index++];
            const Row *r=&l->rows[c->row];
            c->rect.y=r->rect.y; c->rect.h=r->rect.h;
        }
        block->top=top; block->bottom=y; top=y;
    }
    return true;
}
/* Commit drops overwritten objects from the old layout; rollback drops newly
 * shaped objects from the candidate. Borrowed runs may surround several
 * independently resolved citations. An incomplete final block is owned. */
static void release_unshared(CeRichLayout *discard,CeRichLayout *candidate,size_t prefix) {
    size_t owned=0;
    for(size_t i=0;i<candidate->block_count;i++) {
        if(!candidate->blocks[i].borrowed) continue;
        size_t from=(discard==candidate || i<prefix)?i:discard->block_count-(candidate->block_count-i);
        size_t first=from?discard->blocks[from-1].fragments:0;
        free_fragment_range(discard,owned,first);
        owned=discard->blocks[from].fragments;
        candidate->blocks[i].borrowed=false;
    }
    free_fragment_range(discard,owned,discard->fragment_count);
    discard->fragment_count=0;
}
static bool block_separator(CeRichLayout *l,size_t offset) {
    Row *r=&l->rows[l->row_count-1];
    return cluster(l,offset,offset+1,(SDL_FRect){r->rect.x+r->rect.w,r->rect.y,2,r->rect.h},l->row_count-1);
}
static bool update_layout(CeRichLayout *l,const CeDocument *doc,float width,const CeRichTheme *theme,
                          bool controlled,const CeRichCitationSource *source) {
    if(!l || !doc || !theme) return false;
    if(theme->line_spacing < -1 || theme->line_spacing > 1) return error(l,"Invalid writing line spacing");
    if(source && !source->resolve) return error(l,"Citation source has no resolver");
    if(!isfinite(width) || width<1 || width>1000000) return error(l,"Rich layout width must be between 1 and 1000000 pixels");
    const char *text=ce_document_text(doc);
    if(ce_document_length(doc)>INT_MAX) return error(l,"Document is too long for SDL_ttf byte offsets");
    if(!ce_rich_layout_supports_text(text)) return error(l,"Rich text bidirectional layout is not yet supported; keep the plain view for this document");
    CeJsonRange *ranges=NULL;
    char *snapshot=ce_document_export_indexed_json(doc,&ranges);
    if(!snapshot) return error(l,"Unable to copy document for rich layout");
    float size=l->requested_size>0?l->requested_size:TTF_GetFontSize(l->base);
    Uint32 base_generation=TTF_GetFontGeneration(l->base);
    Uint32 fallback_generation=l->fallback?TTF_GetFontGeneration(l->fallback):0;
    bool same_fonts=l->snapshot && l->font_size==size && l->base_generation==base_generation &&
                    l->fallback_generation==fallback_generation;
    bool same_geometry=same_fonts && width==l->width && theme_eq(theme,&l->theme);
    bool same_citations=controlled==l->controlled_citations && (source!=NULL)==l->citation_source &&
                        (!source || source->revision==l->citation_revision);
    if(same_geometry && same_citations && !strcmp(snapshot,l->snapshot)) {
        free(ranges); free(snapshot); l->error[0]=0; return true;
    }
    CeRichLayout next={0};
    next.renderer=l->renderer; next.base=l->base; next.fallback=l->fallback; next.width=width; next.theme=*theme; next.font_size=size;
    next.max_texture_size=(int)SDL_GetNumberProperty(SDL_GetRendererProperties(l->renderer),
                                                     SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER,0);
    /* Harvest only the styles used by this revision. The old layout keeps
     * ownership until commit; rollback frees only newly created pairs. */
    next.font_source=same_fonts?l:NULL;
    next.base_generation=base_generation; next.fallback_generation=fallback_generation;
    next.images=l->images; next.requested_size=l->requested_size; next.line_height=l->line_height;

    if(same_geometry) next.marker_height=l->marker_height;
    next.snapshot=snapshot; next.block_json=ranges; next.text_length=ce_document_length(doc); next.generation=l->generation+1;
    next.controlled_citations=controlled; next.citation_source=source!=NULL;
    next.citation_revision=source?source->revision:0;
    size_t count=ce_document_block_count(doc),index=0;
    next.blocks=count?calloc(count,sizeof *next.blocks):NULL;
    bool ok=!count || next.blocks;
    if(ok) next.block_count=count;
    if(ok && has_list_blocks(doc,count))
        ok=collect_markers(doc,ce_document_root(doc),next.blocks,&index,NO_MARKER,0,NULL,0) && index==count;
    float y=0;
    CeBlockInfo previous={0};
    size_t prefix=0;
    bool shared=false;
    SharedLines shared_lines={0};
    /* An edit later in the manuscript can change an earlier citation's
     * disambiguation. The source revision covers independent changes only.
     * Re-resolve controlled atoms even if their own JSON is identical. */
    bool reuse_citations=same_citations && !source;
    while(ok && same_geometry && prefix<count && prefix<l->block_count) {
        CeBlockInfo block;
        if(!ce_document_block_info(doc,prefix,&block)) { ok=false; break; }
        if(!same_block(l,&next,prefix,prefix,&block)) break;
        ++prefix;
    }
    /* Match from the end, including after insertions or deletions of blocks. */
    size_t tail=0;
    while(ok && same_geometry && tail<count-prefix && tail<l->block_count-prefix) {
        size_t from=l->block_count-1-tail,to=count-1-tail;
        CeBlockInfo block;
        if(!ce_document_block_info(doc,to,&block)) { ok=false; break; }
        if(!same_block(l,&next,from,to,&block)) break;
        ++tail;
    }
    for(size_t i=0;ok && i<count;i++) {
        BlockLayout *record=&next.blocks[i];
        CeBlockInfo b;
        if(!ce_document_block_info(doc,i,&b)) { ok=false; break; }
        if(i) y+=block_gap(&previous,&b,size);
        if((i<prefix || i>=count-tail) && (reuse_citations || !citation_kind(b.kind))) {
            size_t from=i<prefix?i:l->block_count-(count-i);
            size_t n=i<prefix?prefix-i:count-i;
            if(!reuse_citations) {
                size_t j=1;
                while(j<n && !citation_kind(l->blocks[from+j].kind)) j++;
                n=j;
            }
            if(!copy_layout_blocks(&next,l,from,i,n,b.start)) { ok=false; break; }
            shared=true;
            if(y!=next.blocks[i].top && !reposition_blocks(&next,doc,i,i+n,y)) { ok=false; break; }
            i+=n-1;
            y=next.blocks[i].bottom;
            ok=ce_document_block_info(doc,i,&previous);
            if(ok && i+1<count) ok=block_separator(&next,previous.end);
            continue;
        }
        previous=b;
        next.block_fonts[0]=next.block_fonts[1]=0;
        float indent=fminf((float)b.depth*size*1.35f,fmaxf(0,width-size*3));
        if(b.kind==CE_BLOCK_QUOTE || b.kind==CE_BLOCK_CODE) indent+=fminf(14,width*.1f);
        float top=y;
        size_t first_row=next.row_count;
        if(b.kind==CE_BLOCK_TABLE) ok=layout_table(&next,&b,ce_document_block_node(doc,i),indent,&y);
        else if(b.kind==CE_BLOCK_IMAGE || citation_kind(b.kind) || b.kind==CE_BLOCK_UNKNOWN)
            ok=layout_document_atom(&next,doc,i,&b,controlled,source,indent,&y);
        else if(b.kind==CE_BLOCK_RULE) {
            SDL_FRect r={indent,y,fmaxf(1,width-indent),size};
            ok=fragment(&next,NULL,(SDL_FRect){indent,y+size*.5f,r.w,2},true,theme->atom_border,false) &&
                cluster(&next,b.start,b.end,r,next.row_count) && row(&next,b.start,b.end,r); y+=size;
        }
        else {
            const CeRichLayout *prior=same_geometry && count==l->block_count && i>=prefix && i<count-tail?l:NULL;
            OldLines old=old_lines(prior,i,&b,&shared_lines);
            size_t start=b.start;
            do {
                size_t end=start;
                while(end<b.end && text[end]!='\n') end++;
                if(!layout_segment(&next,doc,&b,text,start,end,indent,&y,&old,fmaxf(1,width-indent),NULL)) { ok=false; break; }
                if(end==b.end) break;
                Row *r=&next.rows[next.row_count-1];
                if(!cluster(&next,end,end+1,(SDL_FRect){r->rect.x+r->rect.w,r->rect.y,2,r->rect.h},next.row_count-1)) { ok=false; break; }
                start=end+1;
            } while(start<=b.end);
        }
        if(ok && b.kind==CE_BLOCK_TASK) {
            /* Draw both states in the same gutter, including with fonts that
             * have no ballot-box glyph. The marker has no document offset. */
            float side=floorf(fminf(size*.72f,indent)), gap=fminf(size*.25f,indent-side);
            if(side>=2) {
                SDL_FRect r={roundf(indent-gap-side),roundf(top+(next.rows[first_row].rect.h-side)*.5f),side,side};
                ok=fragment(&next,NULL,r,false,theme->text,false);
                if(ok) {
                    Fragment *f=&next.fragments[next.fragment_count-1];
                    f->checkbox=true; f->checked=b.checked;
                }
            }
        } else if(ok && record->marker) {
            char prefix[64]; format_marker(record,prefix);
            TTF_Text *marker=make_text(&next,0,prefix,strlen(prefix),theme->text);
            int w=0,h=0;
            if(!marker || !TTF_GetTextSize(marker,&w,&h)) { TTF_DestroyText(marker); ok=false; }
            else {
                next.marker_height=fmaxf(next.marker_height,(float)h);
                ok=fragment(&next,marker,(SDL_FRect){fmaxf(0,indent-size*.3f-(float)w),top,(float)w,(float)h},false,(SDL_Color){0},false);
            }
        }
        if(ok && b.kind==CE_BLOCK_QUOTE)
            ok=fragment(&next,NULL,(SDL_FRect){indent-10,top,3,y-top},true,theme->atom_border,false);
        if(ok && b.kind==CE_BLOCK_CODE)
            ok=fragment(&next,NULL,(SDL_FRect){0,top,width,y-top},true,theme->atom_background,false);
        if(ok) {
            next.blocks[i]=(BlockLayout){next.fragment_count,next.cluster_count,next.row_count,
                next.texture_bytes,next.citation_work,top,y,{next.block_fonts[0],next.block_fonts[1]},
                b.kind,(Uint16)b.depth,record->marker,false,record->ordinal};
            if(i+1<count && next.row_count>first_row) ok=block_separator(&next,b.end);
        }
    }
    next.height=y>0?y:ceilf(size*l->line_height);
    if(ok && !next.row_count) {
        SDL_FRect empty={0,0,0,next.height};
        ok=row(&next,0,0,empty) && cluster(&next,0,0,empty,0);
    }
    /* Image textures stay resident. Every italic bitmap must have room to
     * draw at least once, including runs shared with the previous revision. */
    if(ok && next.texture_bytes) {
        size_t available=MAX_TEXTURE_BYTES-next.texture_bytes;
        for(size_t i=0;i<next.fragment_count;i++) {
            Fragment *f=&next.fragments[i];
            if(!f->italic) continue;
            int w,h;
            if(!TTF_GetTextSize(f->text,&w,&h) || (uint64_t)w*(uint64_t)h*4>available) {
                ok=error(&next,"Italic texture exceeds the available image and text budget");
                break;
            }
        }
    }
    if(!ok) error(l,*next.error?next.error:SDL_GetError());
    if(shared_lines.count) shared=true;
    settle_shared_lines(l,&next,&shared_lines,ok);
    if(shared) release_unshared(ok?l:&next,&next,prefix);
    if(!ok) {
        clear(&next,l); return false;
    }
    next.font_source=NULL;
    if(shared || (same_fonts && keep_glyph_atlas(l,&next))) {
        next.engine=l->engine; next.engine_bytes=l->engine_bytes; l->engine=NULL;
    }
    if(same_fonts && l->italic && l->italic->bytes<=MAX_TEXTURE_BYTES-next.texture_bytes) {
        next.italic=l->italic; l->italic=NULL;
    }
    clear(l,&next); *l=next; return true;
}
bool ce_rich_layout_update(CeRichLayout *l,const CeDocument *doc,float width,const CeRichTheme *theme) {
    return update_layout(l,doc,width,theme,false,NULL);
}
bool ce_rich_layout_update_citations(CeRichLayout *l,const CeDocument *doc,float width,
                                     const CeRichTheme *theme,const CeRichCitationSource *source) {
    return update_layout(l,doc,width,theme,true,source);
}
/* Clusters are appended in UTF-8 document order. Blank rows may add an
 * empty cluster at the same offset as the following paragraph separator. */
static size_t cluster_after(const CeRichLayout *l,size_t offset) {
    size_t low=0,high=l->cluster_count;
    while(low<high) {
        size_t mid=low+(high-low)/2;
        if(l->clusters[mid].end<=offset) low=mid+1;
        else high=mid;
    }
    return low;
}
static size_t row_at_y(const CeRichLayout *l,float y) {
    size_t low=0,high=l->row_count-1;
    while(low<high) {
        size_t mid=low+(high-low)/2;
        SDL_FRect r=l->rows[mid].rect;
        if(y>=r.y+r.h) low=mid+1;
        else high=mid;
    }
    /* In the space between blocks, choose the nearer of the two lines. */
    if(low && y<l->rows[low].rect.y) {
        SDL_FRect previous=l->rows[low-1].rect;
        if(y-(previous.y+previous.h)<l->rows[low].rect.y-y) --low;
    }
    return low;
}
static const Row *row_at_offset(const CeRichLayout *l,size_t offset,bool trailing) {
    if(!l || !l->row_count || offset>l->text_length) return NULL;
    size_t low=0,high=l->row_count;
    while(low+1<high) {
        size_t mid=low+(high-low)/2;
        if(l->rows[mid].start<=offset) low=mid;
        else high=mid;
    }
    if(trailing && low && l->rows[low].start==offset && l->rows[low-1].end==offset) --low;
    return &l->rows[low];
}
bool ce_rich_layout_row_rect(const CeRichLayout *l,size_t offset,bool trailing,SDL_FRect *rect) {
    const Row *r=row_at_offset(l,offset,trailing);
    if(!r || !rect) return false;
    *rect=r->rect;
    return true;
}
bool ce_rich_layout_caret_affinity(const CeRichLayout *l,size_t offset,bool trailing,SDL_FRect *rect) {
    if(!l || !rect || !l->row_count || offset>l->text_length) return false;
    if(trailing && offset) {
        size_t prior=cluster_after(l,offset-1);
        if(prior<l->cluster_count) {
            const Row *r=&l->rows[l->clusters[prior].row];
            if(r->end==offset && r->start<offset) {
                *rect=(SDL_FRect){r->rect.x+r->rect.w,r->rect.y,1.5f,r->rect.h};
                return true;
            }
        }
    }
    size_t i=cluster_after(l,offset);
    if(i<l->cluster_count) {
        const Cluster *c=&l->clusters[i];
        *rect=(SDL_FRect){c->rect.x,c->rect.y,1.5f,c->rect.h}; return true;
    }
    const Row *last=&l->rows[l->row_count-1];
    *rect=(SDL_FRect){last->rect.x+last->rect.w,last->rect.y,1.5f,last->rect.h}; return true;
}
bool ce_rich_layout_caret(const CeRichLayout *l,size_t offset,SDL_FRect *rect) {
    return ce_rich_layout_caret_affinity(l,offset,false,rect);
}
size_t ce_rich_layout_step(const CeRichLayout *l,size_t offset,int direction) {
    if(!l) return 0;
    if(direction<0) {
        if(!offset || !l->cluster_count) return 0;
        size_t i=cluster_after(l,offset-1);
        return l->clusters[i<l->cluster_count?i:l->cluster_count-1].start;
    }
    size_t i=cluster_after(l,offset);
    if(i<l->cluster_count) return l->clusters[i].end;
    return l->text_length;
}
float ce_rich_layout_adjacent_line_y(const CeRichLayout *l,float y,int direction) {
    if(!l || !l->row_count || !isfinite(y)) return y;
    size_t index=row_at_y(l,y);
    if(direction<0) {
        if(!index) return l->rows[0].rect.y-1;
        --index;
    } else if(index+1<l->row_count) ++index;
    SDL_FRect target=l->rows[index].rect;
    return target.y+target.h*.5f;
}
size_t ce_rich_layout_hit_test(const CeRichLayout *l,float x,float y) {
    if(!l || !l->row_count || !isfinite(x) || !isfinite(y)) return 0;
    if(y<l->rows[0].rect.y) return l->rows[0].start;
    size_t index=row_at_y(l,y);
    const Row *r=&l->rows[index];
    if(x<=r->rect.x || r->start==r->end) return r->start;
    for(size_t i=cluster_after(l,r->start);i<l->cluster_count;i++) {
        const Cluster *c=&l->clusters[i];
        if(c->row!=index || c->start>=r->end) break;
        if(x<c->rect.x+c->rect.w*.5f) return c->start;
        if(x<c->rect.x+c->rect.w) return c->end;
    }
    return r->end;
}
void ce_rich_layout_selection_rects(const CeRichLayout *l,size_t a,size_t b,CeRichRectCallback callback,void *userdata) {
    if(!l || !callback || a>=b) return;
    SDL_FRect pending={0}; bool have=false; size_t row_index=0;
    for(size_t i=cluster_after(l,a);i<l->cluster_count;i++) {
        const Cluster *c=&l->clusters[i];
        if(c->start>=b) break;
        SDL_FRect r=c->rect; if(r.w<2) r.w=2;
        if(have && row_index==c->row && fabsf(pending.x+pending.w-r.x)<2) pending.w=r.x+r.w-pending.x;
        else { if(have) callback(&pending,userdata); pending=r; row_index=c->row; have=true; }
    }
    if(have) callback(&pending,userdata);
}
typedef struct { SDL_Renderer *renderer; float x,y; bool ok; } DrawSelection;
static void draw_selection(const SDL_FRect *rect,void *userdata) {
    DrawSelection *d=userdata; SDL_FRect r=*rect; r.x+=d->x; r.y+=d->y;
    if(!SDL_RenderFillRect(d->renderer,&r)) d->ok=false;
}
static TTF_Font *scaled_italic_font(TTF_Font *source,int scale) {
    TTF_Font *font=TTF_CopyFont(source);
    if(!font) return NULL;
    TTF_SetFontStyle(font,TTF_GetFontStyle(source));
    if(TTF_SetFontSize(font,scale*TTF_GetFontSize(source))) return font;
    TTF_CloseFont(font); return NULL;
}
static TTF_Font *italic_font(CeRichLayout *l,TTF_Font *source,int scale,size_t length) {
    ItalicCache *cache=l->italic;
    Uint32 gen=TTF_GetFontGeneration(source);
    /* SDL_ttf keeps glyph bitmaps on each face. Renew the pair after 1 KiB
     * of uncached runs; an individual longer run uses a fresh pair. */
    if(cache->font && cache->generation==gen && cache->scale==scale && cache->font_bytes+length<=1024) {
        cache->font_bytes+=length; return cache->font;
    }
    TTF_Font *font=scaled_italic_font(source,scale),*fallback=NULL;
    if(!font) return NULL;
    for(size_t i=0;i<FONT_COUNT;i++) if(l->fonts[i]==source && l->fallbacks[i]) {
        fallback=scaled_italic_font(l->fallbacks[i],scale);
        if(!fallback || !TTF_AddFallbackFont(font,fallback)) {
            TTF_CloseFont(font); if(fallback) TTF_CloseFont(fallback); return NULL;
        }
        break;
    }
    if(cache->font) TTF_CloseFont(cache->font);
    if(cache->fallback) TTF_CloseFont(cache->fallback);
    cache->font=font; cache->fallback=fallback; cache->generation=gen; cache->scale=scale; cache->font_bytes=length;
    return font;
}
static SDL_Texture *find_natural(ItalicCache *cache,Uint32 hash,Uint32 generation,
                                 SDL_Color color,const char *text,size_t length) {
    if(!cache->bucket_count) return NULL;
    for(NaturalRun *r=cache->buckets[hash&(cache->bucket_count-1)];r;r=r->chain) {
        if(r->hash!=hash || r->generation!=generation || !color_eq(r->color,color) ||
           r->length!=length || memcmp(r->text,text,length)) continue;
        if(cache->newest!=r) { unlink_natural(cache,r); touch_natural(cache,r); }
        else r->frame=cache->frame;
        return r->texture;
    }
    return NULL;
}
/* Natural-size textures can be tiny (including single colored syllables).
 * Scale the index with actual demand. Reserve the existing 48 sharp slots'
 * pixels and keys first, then evict natural runs in least-recently-used order. */
static bool make_natural_room(ItalicCache *cache,size_t bytes,size_t budget,size_t length) {
    if(bytes>budget || cache->bytes-cache->natural_bytes>budget-bytes) return false;
    while(cache->natural_count>=NATURAL_RUN_LIMIT || cache->bytes>budget-bytes ||
          cache->key_bytes>ITALIC_KEY_BYTES-length-1) {
        if(!cache->oldest || cache->oldest->frame==cache->frame) return false;
        evict_oldest_natural(cache);
    }
    if(cache->natural_count>=cache->bucket_count && cache->bucket_count<NATURAL_RUN_LIMIT) {
        size_t count=cache->bucket_count?cache->bucket_count*2:16;
        NaturalRun **buckets=calloc(count,sizeof *buckets);
        if(buckets) {
            for(NaturalRun *r=cache->oldest;r;r=r->newer) {
                size_t slot=r->hash&(count-1);
                r->chain=buckets[slot]; buckets[slot]=r;
            }
            free(cache->buckets); cache->buckets=buckets; cache->bucket_count=count;
        }
    }
    return cache->bucket_count!=0;
}
static bool retain_natural(ItalicCache *cache,SDL_Texture *texture,Uint32 hash,Uint32 generation,
                           SDL_Color color,const char *text,size_t length,size_t bytes) {
    NaturalRun *r=malloc(sizeof *r+length+1);
    if(!r) return false;
    size_t slot=hash&(cache->bucket_count-1);
    *r=(NaturalRun){.chain=cache->buckets[slot],.texture=texture,.hash=hash,.generation=generation,
                    .color=color,.bytes=bytes,.length=length};
    memcpy(r->text,text,length+1); cache->buckets[slot]=r;
    touch_natural(cache,r); ++cache->natural_count;
    cache->bytes+=bytes; cache->natural_bytes+=bytes; cache->key_bytes+=length+1;
    return true;
}
static ItalicRun *sharp_cache_slot(ItalicCache *cache,size_t bytes,size_t budget,size_t length) {
    if(!cache || bytes>budget) return NULL;
    for(;;) {
        ItalicRun *slot=NULL,*cold=NULL;
        for(size_t i=0;i<SDL_arraysize(cache->runs);i++) {
            ItalicRun *run=&cache->runs[i];
            if(!run->texture) slot=run;
            else if(run->frame!=cache->frame && (!cold || run->frame<cold->frame)) cold=run;
        }
        if(slot && cache->bytes-cache->natural_bytes<=budget-bytes) {
            while(cache->oldest && (cache->bytes>budget-bytes || cache->key_bytes>ITALIC_KEY_BYTES-length-1))
                evict_oldest_natural(cache);
            return slot;
        }
        if(!cold) return NULL;
        release_italic_run(cache,cold);
    }
}
/* Try the visible run at the requested density. A 1x run can be drawn once
 * without occupying a cache slot (e.g. a very wide line or a packed frame).
 * The font's natural-size blended bitmap is the fallback for a dense run. */
static SDL_Texture *italic_texture(CeRichLayout *l,const Fragment *part,int scale,bool *temporary) {
    ItalicCache *cache=l->italic;
    TTF_Font *source=TTF_GetTextFont(part->text);
    Uint32 generation=TTF_GetFontGeneration(source);
    SDL_Color color;
    if(!TTF_GetTextColor(part->text,&color.r,&color.g,&color.b,&color.a)) return NULL;
    const char *text=part->text->text;
    size_t length=strlen(text);
    bool cacheable=cache && length<=4096;
    Uint32 hash=0;
    if(cacheable && scale==1) {
        hash=SDL_murmur3_32(text,length,SDL_murmur3_32(&color,sizeof color,generation));
        SDL_Texture *hit=find_natural(cache,hash,generation,color,text,length);
        if(hit) return hit;
    } else if(cacheable) {
        bool sharp_slot_available=false;
        for(size_t i=0;i<SDL_arraysize(cache->runs);i++) {
            ItalicRun *run=&cache->runs[i];
            if(run->texture && run->generation==generation && run->scale==scale &&
               color_eq(run->color,color) && !strcmp(run->text,text)) {
                run->frame=cache->frame; return run->texture;
            }
            if(!run->texture || run->frame!=cache->frame) sharp_slot_available=true;
        }
        if(!sharp_slot_available) return NULL;
    }
    TTF_Font *font=source;
    int w,h;
    if(scale>1) {
        if(!cacheable) return NULL;
        font=italic_font(l,source,scale,length);
        if(!font || !TTF_GetStringSize(font,text,length,&w,&h)) return NULL;
    } else if(!TTF_GetTextSize(part->text,&w,&h)) return NULL;
    size_t available=MAX_TEXTURE_BYTES-l->texture_bytes;
    if(w<=0 || h<=0 || (uint64_t)w*(uint64_t)h*4>available) {
        SDL_SetError("Italic texture exceeds the available image and text budget");
        return NULL;
    }
    size_t bytes=(size_t)w*h*4;
    size_t budget=SDL_min(ITALIC_CACHE_BYTES,available);
    ItalicRun *sharp=scale>1?sharp_cache_slot(cache,bytes,budget,length):NULL;
    if(scale>1 && !sharp) return NULL;
    bool natural=scale==1 && cacheable && make_natural_room(cache,bytes,budget,length);
    /* A one-shot texture still shares the full payload budget with images
     * and retained runs. Release pixels first if they would crowd it out. */
    if(cache && !natural && !sharp) {
        while(cache->oldest && cache->bytes>available-bytes) evict_oldest_natural(cache);
        for(size_t i=0;i<SDL_arraysize(cache->runs) && cache->bytes>available-bytes;i++)
            release_italic_run(cache,&cache->runs[i]);
    }
    SDL_Surface *surface=TTF_RenderText_Blended(font,text,length,color);
    if(!surface) return NULL;
    if(surface->w!=w || surface->h!=h || surface->pitch<=0 ||
       (uint64_t)surface->pitch*surface->h>MAX_TEXTURE_BYTES) {
        SDL_DestroySurface(surface); SDL_SetError("Italic surface metrics do not match layout"); return NULL;
    }
    SDL_Texture *texture=SDL_CreateTextureFromSurface(l->renderer,surface);
    SDL_DestroySurface(surface);
    if(!texture) return NULL;
    if(scale>1 && !SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_LINEAR)) {
        SDL_DestroyTexture(texture); return NULL;
    }
    if(natural && retain_natural(cache,texture,hash,generation,color,text,length,bytes)) return texture;
    char *copy=sharp?dupstr(text):NULL;
    if(copy) {
        *sharp=(ItalicRun){texture,copy,generation,color,scale,bytes,cache->frame};
        cache->bytes+=bytes; cache->key_bytes+=length+1;
    } else *temporary=true;
    return texture;
}
static bool draw_italic(CeRichLayout *l,const Fragment *part,const SDL_FRect *destination,int scale) {
    if(!l->italic) {
        l->italic=calloc(1,sizeof *l->italic);
        if(l->italic) l->italic->display_scale=scale;
    }
    bool temporary=false;
    SDL_Texture *texture=italic_texture(l,part,scale,&temporary);
    if(!texture && scale>1) texture=italic_texture(l,part,1,&temporary);
    if(!texture) return error(l,SDL_GetError());
    bool ok=SDL_RenderTexture(l->renderer,texture,NULL,destination);
    if(temporary) SDL_DestroyTexture(texture);
    return ok;
}
/* Ordinary text runs stay in row order. Runs on one baseline can have
 * different tops, so search at the outer edges of the complete rows. */
static size_t first_run_at_y(const CeRichLayout *l,size_t low,size_t high,float y) {
    while(low<high) {
        size_t mid=low+(high-low)/2;
        if(l->fragments[mid].rect.y<y) low=mid+1;
        else high=mid;
    }
    return low;
}
/* Decorations and bibliography columns can be out of fragment order inside
 * a block. Only the block boundaries are sorted. A list marker can extend
 * below a short image or rule. Leave room for rounding at deep scroll offsets
 * before applying the original per-fragment test in screen coordinates. */
static void visible_fragments(const CeRichLayout *l,float y,const SDL_FRect *view,size_t *first,size_t *end) {
    float slop=2+4*FLT_EPSILON*(l->height+fabsf(y)+fabsf(view->y));
    float top=view->y-y-slop,bottom=view->y+view->h-y+slop;
    size_t low=0,high=l->block_count;
    while(low<high) {
        size_t mid=low+(high-low)/2;
        const BlockLayout *block=&l->blocks[mid];
        if(fmaxf(block->bottom,block->top+l->marker_height)<top) low=mid+1;
        else high=mid;
    }
    size_t first_block=low;
    *first=low?l->blocks[low-1].fragments:0;
    high=l->block_count;
    while(low<high) {
        size_t mid=low+(high-low)/2;
        if(l->blocks[mid].top<=bottom) low=mid+1;
        else high=mid;
    }
    *end=low?l->blocks[low-1].fragments:0;
    if(low-first_block==1 && *end-*first>64) {
        const BlockLayout *block=&l->blocks[first_block];
        if(!block->marker && (block->kind==CE_BLOCK_PARAGRAPH || block->kind==CE_BLOCK_HEADING)) {
            const SDL_FRect head=l->rows[row_at_y(l,top)].rect,tail=l->rows[row_at_y(l,bottom)].rect;
            *first=first_run_at_y(l,*first,*end,head.y-slop);
            *end=first_run_at_y(l,*first,*end,tail.y+tail.h+slop);
        }
    }
}
#include "rich_image_draw.inc"
bool ce_rich_layout_draw(CeRichLayout *l,float x,float y,const SDL_FRect *viewport,size_t a,size_t b) {
    if(!l || !l->renderer) return false;
    SDL_Renderer *renderer=l->renderer;
    int raster_scale=(int)ceilf(ce_text_pixel_density(renderer));
    if(l->italic && raster_scale!=l->italic->display_scale) {
        free_italic_cache(l->italic); l->italic=NULL;
    }
    if(l->italic) ++l->italic->frame;
    SDL_Rect old_clip; bool clipped=SDL_RenderClipEnabled(renderer);
    SDL_GetRenderClipRect(renderer,&old_clip);
    SDL_Color old_color; SDL_GetRenderDrawColor(renderer,&old_color.r,&old_color.g,&old_color.b,&old_color.a);
    SDL_BlendMode old_blend; SDL_GetRenderDrawBlendMode(renderer,&old_blend);
    bool ok=true;
    if(viewport) {
        SDL_Rect clip={(int)floorf(viewport->x),(int)floorf(viewport->y),(int)ceilf(viewport->w),(int)ceilf(viewport->h)};
        if(clipped) { SDL_Rect intersection; if(SDL_GetRectIntersection(&clip,&old_clip,&intersection)) clip=intersection; else clip=(SDL_Rect){0,0,0,0}; }
        if(!SDL_SetRenderClipRect(renderer,&clip)) ok=false;
    }
    SDL_Rect target={0};
    if(!SDL_GetRenderViewport(renderer,&target)) ok=false;
    target.x=0; target.y=0; /* Draw coordinates are relative to the viewport. */
    if(SDL_RenderClipEnabled(renderer)) {
        SDL_Rect clip;
        if(!SDL_GetRenderClipRect(renderer,&clip)) ok=false;
        else if(!SDL_GetRectIntersection(&target,&clip,&target)) target=(SDL_Rect){0,0,0,0};
    }
    SDL_FRect visible;
    SDL_RectToFRect(&target,&visible);
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    /* Backgrounds precede selection, which precedes glyphs. */
    bool italic_ok=true;
    size_t first_fragment=0,fragment_end=l->fragment_count;
    if(viewport) visible_fragments(l,y,viewport,&first_fragment,&fragment_end);
    for(size_t i=first_fragment;ok && i<fragment_end;i++) {
        Fragment *f=&l->fragments[i];
        if(!f->highlighted && !f->atom) continue;
        SDL_FRect r=f->rect; r.x+=x; r.y+=y;
        if(viewport && (r.y+r.h<viewport->y || r.y>viewport->y+viewport->h)) continue;
        if (f->cell_width) r.w=fmaxf(0,fminf(r.w,x+f->cell_left+f->cell_width-r.x));
        SDL_Color color=f->background;
        SDL_SetRenderDrawColor(renderer,color.r,color.g,color.b,color.a);
        if(f->comment) {
            /* Inset rounded caps without changing the shaped text or hit boxes.
             * Non-overlapping bands preserve the translucent fill. */
            r.y+=r.h*.1f; r.h*=.80f;
            int radius=(int)fminf(5,fminf(r.w,r.h)*.5f);
            for(int j=0;ok && j<radius;j++) {
                float dy=radius-j-.5f, inset=radius-sqrtf(radius*radius-dy*dy);
                SDL_FRect band={r.x+inset,r.y+j,r.w-2*inset,1};
                ok=SDL_RenderFillRect(renderer,&band);
                band.y=r.y+r.h-j-1;
                ok=ok && SDL_RenderFillRect(renderer,&band);
            }
            r.y+=radius; r.h-=2*radius;
        }
        ok=ok && SDL_RenderFillRect(renderer,&r);
        if(f->atom) { color=l->theme.atom_border; SDL_SetRenderDrawColor(renderer,color.r,color.g,color.b,color.a); ok=ok && SDL_RenderRect(renderer,&r); }
    }
    SDL_Color color=l->theme.selection;
    SDL_SetRenderDrawColor(renderer,color.r,color.g,color.b,color.a);
    DrawSelection selection={renderer,x,y,true};
    if(viewport && l->row_count && a<b) {
        const Row *first=&l->rows[row_at_y(l,viewport->y-y)];
        const Row *last=&l->rows[row_at_y(l,viewport->y+viewport->h-y)];
        a=SDL_max(a,first->start);
        /* Include a selected paragraph separator at the last visible row. */
        b=SDL_min(b,last->end+1);
    }
    ce_rich_layout_selection_rects(l,a,b,draw_selection,&selection);
    ok=ok && selection.ok;
    SDL_Rect page_clip;
    bool page_clipped=SDL_RenderClipEnabled(renderer);
    SDL_GetRenderClipRect(renderer,&page_clip);
    for(size_t i=first_fragment;ok && i<fragment_end;i++) {
        Fragment *f=&l->fragments[i];
        if(f->checkbox) {
            SDL_FRect r=f->rect; r.x+=x; r.y+=y;
            SDL_Color ink=l->theme.text;
            SDL_SetRenderDrawColor(renderer,ink.r,ink.g,ink.b,ink.a);
            ok=SDL_RenderRect(renderer,&r);
            if(ok && f->checked) {
                SDL_FPoint tick[]={{r.x+r.w*.18f,r.y+r.h*.50f},{r.x+r.w*.42f,r.y+r.h*.74f},
                                   {r.x+r.w*.83f,r.y+r.h*.23f}};
                ok=SDL_RenderLines(renderer,tick,3);
            }
            continue;
        }
        if(!f->text && !f->texture) continue;
        if(viewport && (y+f->rect.y+f->rect.h<viewport->y || y+f->rect.y>viewport->y+viewport->h)) continue;
        if (f->cell_width) {
            int left=(int)ceilf(x+f->cell_left);
            SDL_Rect clip={left,(int)floorf(y+f->rect.y),(int)floorf(x+f->cell_left+f->cell_width)-left,
                           (int)ceilf(f->rect.h)+1};
            if (clip.w<=0) continue;
            if (page_clipped && !SDL_GetRectIntersection(&clip,&page_clip,&clip)) continue;
            if (!SDL_SetRenderClipRect(renderer,&clip)) { ok=false; break; }
        }
        float padding=f->atom?8:0;
        float left=x+f->rect.x+padding,top=y+f->rect.y+padding;
        if(f->texture || f->italic) {
            SDL_FRect destination={left,top,f->rect.w,f->rect.h};
            if(f->texture) ok=draw_image(renderer,f->texture,&destination,&visible);
            else if(SDL_HasRectIntersectionFloat(&visible,&destination) && !draw_italic(l,f,&destination,raster_scale)) {
                italic_ok=false;
                continue;
            }
        } else {
            int sharp=ce_draw_text_sharp(renderer,f->text,left,top);
            if(sharp) ok=sharp>0;
            else {
                if(!l->engine) l->engine=TTF_CreateRendererTextEngine(renderer);
                ok=l->engine!=NULL;
                if(ok && TTF_GetTextEngine(f->text)!=l->engine) {
                    ok=TTF_SetTextEngine(f->text,l->engine);
                    if(ok && f->text->text && l->engine_bytes<ENGINE_REUSE_BYTES)
                        l->engine_bytes+=SDL_strnlen(f->text->text,ENGINE_REUSE_BYTES-l->engine_bytes);
                }
                if(ok) ok=TTF_DrawRendererText(f->text,left,top);
            }
        }
        if(ok && f->underline) {
            SDL_Color ink=f->foreground;
            SDL_SetRenderDrawColor(renderer,ink.r,ink.g,ink.b,ink.a);
            SDL_FRect line={x+f->rect.x,y+f->rect.y+f->underline_y,f->rect.w,fmaxf(1,l->font_size*.055f)};
            ok=SDL_RenderFillRect(renderer,&line);
        }
        if(ok && f->strike) {
            SDL_Color ink=f->foreground;
            SDL_SetRenderDrawColor(renderer,ink.r,ink.g,ink.b,ink.a);
            SDL_FRect line={x+f->rect.x,y+f->rect.y+f->strike_y,f->rect.w,fmaxf(1,l->font_size*.055f)};
            ok=SDL_RenderFillRect(renderer,&line);
        }
        if (f->cell_width && !SDL_SetRenderClipRect(renderer,page_clipped ? &page_clip : NULL)) ok=false;
    }
    SDL_SetRenderClipRect(renderer,clipped?&old_clip:NULL);
    SDL_SetRenderDrawBlendMode(renderer,old_blend);
    SDL_SetRenderDrawColor(renderer,old_color.r,old_color.g,old_color.b,old_color.a);
    return ok && italic_ok;
}
