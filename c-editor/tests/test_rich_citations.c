/* Include the implementation only in this test TU to inspect the actual shaped
 * rectangles/font objects; assertions exercise public update/draw/hit APIs.
 * Do not also compile rich_layout.c into this executable. */
#include "rich_layout.h"
#include "../src/document_internal.h"
#include "citation_cache.h"
#include "csl_document.h"
#include "cJSON.h"
#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { FRAME_UNLIMITED,FRAME_LIMITED,FRAME_REJECTED };
static SDL_AtomicInt frame_limit;
static SDL_malloc_func original_malloc;
static SDL_calloc_func original_calloc;
static SDL_realloc_func original_realloc;
static bool reject_frame_request(size_t count,size_t bytes) {
    if(!bytes || count<=(6u*1024*1024)/bytes || !SDL_GetAtomicInt(&frame_limit)) return false;
    SDL_SetAtomicInt(&frame_limit,FRAME_REJECTED);
    return true;
}
static void *SDLCALL frame_malloc(size_t n) { return reject_frame_request(1,n)?NULL:original_malloc(n); }
static void *SDLCALL frame_calloc(size_t n,size_t bytes) { return reject_frame_request(n,bytes)?NULL:original_calloc(n,bytes); }
static void *SDLCALL frame_realloc(void *p,size_t n) { return reject_frame_request(1,n)?NULL:original_realloc(p,n); }
static size_t allocation_count,allocation_failure;
static bool allocation_ok(void) { return ++allocation_count!=allocation_failure; }
static void *layout_malloc(size_t n) { return allocation_ok()?malloc(n):NULL; }
static void *layout_calloc(size_t n,size_t size) { return allocation_ok()?calloc(n,size):NULL; }
static void *layout_realloc(void *p,size_t n) { return allocation_ok()?realloc(p,n):NULL; }
static bool fail_texture;
static size_t texture_attempts;
static SDL_Texture *layout_texture(SDL_Renderer *renderer,SDL_Surface *surface) {
    ++texture_attempts;
    if(fail_texture) { SDL_SetError("test texture creation failure"); return NULL; }
    return SDL_CreateTextureFromSurface(renderer,surface);
}
#define malloc layout_malloc
#define calloc layout_calloc
#define realloc layout_realloc
#define SDL_CreateTextureFromSurface layout_texture
/* Exercise the shared image/italic ceiling with small, real SDL textures. */
#define MAX_TEXTURE_BYTES ((size_t)8*1024*1024)
#include "../src/rich_layout.c"
#undef SDL_CreateTextureFromSurface
#undef malloc
#undef calloc
#undef realloc

static char message[512];
static const CeCitationCacheHeader header={CE_CITATION_PROCESSOR_PROFILE,"apa","http://www.zotero.org/styles/apa",
    "0000000000000000000000000000000000000000000000000000000000000000",
    "0000000000000000000000000000000000000000","en-us",
    "0000000000000000000000000000000000000000",
    "0000000000000000000000000000000000000000000000000000000000000000"};
typedef struct Source {
    CeCitationCache *citation,*bibliography;
    CeRichCitationStatus status;
    size_t calls;
    bool fail_bibliography;
} Source;
static CeRichCitationStatus resolve(void *context,const cJSON *atom,const CeCitationCache **out,char *err,size_t cap) {
    Source *s=context;s->calls++;
    bool bibliography=!strcmp(jstr(atom,"type"),"zoteroEndnoteSection");
    *out=bibliography?s->bibliography:s->citation;
    CeRichCitationStatus status=bibliography && s->fail_bibliography?CE_RICH_CITATION_ERROR:s->status;
    if(status==CE_RICH_CITATION_ERROR && err && cap) snprintf(err,cap,"Deliberate resolver failure");
    return status;
}
static CeDocument *document(bool bibliography,bool note) {
    CeDocument *d=ce_document_new();assert(d);
    const char *json=bibliography?"{\"type\":\"doc\",\"content\":[{\"type\":\"zoteroEndnoteSection\",\"attrs\":{\"entriesJson\":\"[{\\\"entryHtml\\\":\\\"FAKE APPROXIMATE\\\"}]\"}}]}":
        note?"{\"type\":\"doc\",\"content\":[{\"type\":\"zoteroCitationBlock\",\"attrs\":{\"citationId\":\"c1\",\"note\":\"<literal> 中文🙂\"}}]}":
        "{\"type\":\"doc\",\"content\":[{\"type\":\"zoteroCitationBlock\",\"attrs\":{\"citationId\":\"c1\",\"title\":\"FAKE APPROXIMATE\"}}]}";
    assert(ce_document_import(d,json,CE_FORMAT_JSON,message,sizeof message));return d;
}
static void add(CeCslOutput *out,const char *text,unsigned format,const char *href) {
    assert(ce_csl_output_append(out,text,strlen(text),format,href,message,sizeof message));
}
static CeCitationCache *citation(const char *text,unsigned format) {
    CeCslOutput *output=ce_csl_output_new(NULL,message,sizeof message);assert(output);
    add(output,text,format,NULL);CeCitationCache *cache=NULL;
    assert(ce_citation_cache_from_citation(&header,"c1",output,NULL,&cache,message,sizeof message));
    ce_csl_output_free(output);return cache;
}
static CeCitationCache *bibliography(const char *alignment,bool hanging,unsigned lines,unsigned spacing,const char *entries) {
    const char *prefix="{\"version\":1,\"kind\":\"bibliography\",\"processorProfile\":\"notelab-csl/1\","
        "\"style\":{\"profile\":\"apa\",\"id\":\"http://www.zotero.org/styles/apa\","
        "\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\","
        "\"commit\":\"0000000000000000000000000000000000000000\",\"locale\":\"en-us\","
        "\"localeCommit\":\"0000000000000000000000000000000000000000\"},"
        "\"sourceDigest\":\"0000000000000000000000000000000000000000000000000000000000000000\",";
    size_t size=strlen(prefix)+strlen(entries)+512;char *json=malloc(size);assert(json);
    snprintf(json,size,"%s\"options\":{\"alignment\":\"%s\",\"hangingIndent\":%s,\"lineSpacing\":%u,\"entrySpacing\":%u},\"entries\":%s}",
        prefix,alignment,hanging?"true":"false",lines,spacing,entries);
    CeCitationCache *cache=NULL;
    if(!ce_citation_cache_decode(json,strlen(json),NULL,&cache,message,sizeof message)) { fprintf(stderr,"cache: %s\n",message);abort(); }
    free(json);return cache;
}
static void update_checked(CeRichLayout *l,CeDocument *d,float width,const CeRichTheme *theme,CeRichCitationSource *source) {
    if(!ce_rich_layout_update_citations(l,d,width,theme,source)) { fprintf(stderr,"renderer: %s\n",ce_rich_layout_error(l));abort(); }
}
static Fragment *find_fragment(CeRichLayout *l,const char *prefix,size_t occurrence) {
    for(size_t i=0;i<l->fragment_count;i++) {
        Fragment *f=&l->fragments[i];
        if(f->text && !strncmp(f->text->text,prefix,strlen(prefix)) && !occurrence--) return f;
    }
    return NULL;
}
static void selected(const SDL_FRect *r,void *data) {
    size_t *n=data;assert(r->w>0 && r->h>0);++*n;
}
static void test_citation(CeRichLayout *l,const CeRichTheme *theme) {
    CeCslOutput *out=ce_csl_output_new(NULL,message,sizeof message);assert(out);
    add(out,"Normal ",0,NULL);add(out,"Bold ",CE_CSL_BOLD,NULL);add(out,"Italic ",CE_CSL_ITALIC,NULL);
    add(out,"Under ",CE_CSL_UNDERLINE,NULL);add(out,"2 ",CE_CSL_SUPERSCRIPT,NULL);add(out,"i ",CE_CSL_SUBSCRIPT,NULL);
    add(out,"中文 e",0,NULL);add(out,"́",CE_CSL_ITALIC,NULL);add(out," 👩‍💻 <script>",0,NULL);
    Source state={.status=CE_RICH_CITATION_VALID};
    assert(ce_citation_cache_from_citation(&header,"c1",out,NULL,&state.citation,message,sizeof message));
    ce_csl_output_free(out);
    CeRichCitationSource source={1,&state,resolve};CeDocument *doc=document(false,true);
    update_checked(l,doc,1100,theme,&source);
    Fragment *normal=find_fragment(l,"Normal",0),*bold=find_fragment(l,"Bold",0),*italic=find_fragment(l,"Italic",0);
    Fragment *under=find_fragment(l,"Under",0),*sup=find_fragment(l,"2 ",0),*sub=find_fragment(l,"i ",0),*emoji=find_fragment(l,"👩‍💻",0);
    assert(normal && bold && italic && under && sup && sub && emoji);
    assert(TTF_GetFontStyle(TTF_GetTextFont(bold->text))&TTF_STYLE_BOLD);
    assert(TTF_GetFontStyle(TTF_GetTextFont(italic->text))&TTF_STYLE_ITALIC);
    float baseline=normal->rect.y+(float)TTF_GetFontAscent(TTF_GetTextFont(normal->text));
    assert(under->underline && sup->rect.y+(float)TTF_GetFontAscent(TTF_GetTextFont(sup->text))<baseline &&
           sub->rect.y+(float)TTF_GetFontAscent(TTF_GetTextFont(sub->text))>baseline);
    assert(TTF_GetFontSize(TTF_GetTextFont(sup->text))<TTF_GetFontSize(TTF_GetTextFont(normal->text)));
    TTF_SubString glyph;assert(TTF_GetTextSubString(emoji->text,0,&glyph) && (size_t)glyph.length==strlen("👩‍💻"));
    assert(find_fragment(l,"中文 é",0)); /* No split of combining cluster at the italic edge. */
    assert(find_fragment(l,"摘录：<literal> 中文",0));
    CeBlockInfo block;assert(ce_document_block_info(doc,0,&block));
    assert(l->row_count==1 && l->cluster_count==1);
    size_t count=0;ce_rich_layout_selection_rects(l,block.start,block.end,selected,&count);assert(count==1);
    SDL_FRect caret;assert(ce_rich_layout_caret(l,block.start+1,&caret) && caret.x==0);
    assert(ce_rich_layout_step(l,block.start,1)==block.end);
    assert(ce_rich_layout_step(l,block.end,-1)==block.start);
    assert(ce_rich_layout_hit_test(l,1,caret.h*.9f)==block.start);
    assert(ce_rich_layout_hit_test(l,1099,caret.h*.9f)==block.end);
    size_t generation=ce_rich_layout_generation(l),calls=state.calls;
    update_checked(l,doc,1100,theme,&source);assert(state.calls==calls && ce_rich_layout_generation(l)==generation);
    source.revision++;update_checked(l,doc,1100,theme,&source);assert(state.calls==calls+1);
    ce_citation_cache_free(state.citation);ce_document_free(doc);
    assert(ce_rich_layout_draw(l,0,0,NULL,0,0)); /* All cache and JSON owners are gone. */
}
static const char *columns="[{\"sourceItemId\":\"a\",\"number\":9,\"visible\":true,\"rows\":[{\"kind\":\"two-columns\","
    "\"left\":[{\"text\":\"[9]\",\"format\":0}],\"body\":[{\"text\":\"First long title 中文🙂 continues with enough words to wrap across the available body width.\",\"format\":2}]}]},"
    "{\"sourceItemId\":\"b\",\"number\":10,\"visible\":true,\"rows\":[{\"kind\":\"two-columns\","
    "\"left\":[{\"text\":\"[10]\",\"format\":0}],\"body\":[{\"text\":\"Second long title uses the same body column and keeps complete words.\",\"format\":0}]}]}]";
static const char *flow="[{\"sourceItemId\":\"a\",\"number\":1,\"visible\":true,\"rows\":[{\"kind\":\"flow\","
    "\"body\":[{\"text\":\"Hanging title words continue through multiple long lines and preserve every space and 中文 character in this reference entry.\",\"format\":0}]}]}]";
static void test_bibliography(CeRichLayout *l,const CeRichTheme *theme) {
    Source state={.status=CE_RICH_CITATION_VALID,.bibliography=bibliography("flush",false,1,0,columns)};
    CeRichCitationSource source={10,&state,resolve};CeDocument *doc=document(true,false);
    update_checked(l,doc,340,theme,&source);
    Fragment *first=find_fragment(l,"First",0),*second=find_fragment(l,"Second",0),*nine=find_fragment(l,"[9]",0),*ten=find_fragment(l,"[10]",0);
    assert(first && second && nine && ten && first->rect.x==second->rect.x && nine->rect.x==ten->rect.x);
    assert(first->rect.x>ten->rect.x+ten->rect.w);
    float compact=ce_rich_layout_height(l),distance=second->rect.y-first->rect.y;
    /* Reading appearance leaves the CSL entry baseline and atom size intact. */
    for(int i=-1;i<=1;i++) {
        CeRichTheme writing=*theme; writing.line_spacing=i;
        update_checked(l,doc,340,&writing,&source);
        first=find_fragment(l,"First",0); second=find_fragment(l,"Second",0);
        assert(first && second && second->rect.y-first->rect.y==distance && ce_rich_layout_height(l)==compact);
    }
    ce_citation_cache_free(state.bibliography);state.bibliography=bibliography("flush",false,2,1,columns);source.revision++;
    update_checked(l,doc,340,theme,&source);
    first=find_fragment(l,"First",0);second=find_fragment(l,"Second",0);
    assert(first && second && second->rect.y-first->rect.y>distance*2 && ce_rich_layout_height(l)>compact*1.8f);
    ce_citation_cache_free(state.bibliography);state.bibliography=bibliography("none",true,1,0,flow);source.revision++;
    update_checked(l,doc,260,theme,&source);
    first=find_fragment(l,"Hanging",0);assert(first && first->rect.x==8);
    size_t lines=0;
    for(size_t i=0;i<l->fragment_count;i++) if(l->fragments[i].text) {
        Fragment *f=&l->fragments[i];if(lines++) assert(f->rect.x==48);
    }
    assert(lines>2 && l->cluster_count==1);
    float hanging_height=ce_rich_layout_height(l);
    source.revision++;update_checked(l,doc,900,theme,&source);assert(ce_rich_layout_height(l)<hanging_height);
    ce_citation_cache_free(state.bibliography);ce_document_free(doc);
}
static void test_status_and_atomic(CeRichLayout *l,const CeRichTheme *theme) {
    Source state={.citation=citation("Visible current citation 中文🙂",0),.status=CE_RICH_CITATION_VALID};
    CeRichCitationSource source={50,&state,resolve};CeDocument *doc=document(false,false);
    update_checked(l,doc,500,theme,&source);size_t generation=ce_rich_layout_generation(l);float height=ce_rich_layout_height(l);
    state.status=CE_RICH_CITATION_ERROR;source.revision++;
    assert(!ce_rich_layout_update_citations(l,doc,500,theme,&source));
    assert(strstr(ce_rich_layout_error(l),"Deliberate") && ce_rich_layout_generation(l)==generation && ce_rich_layout_height(l)==height);
    state.status=CE_RICH_CITATION_STALE;source.revision++;update_checked(l,doc,500,theme,&source);
    assert(find_fragment(l,"引用已过期",0) && !find_fragment(l,"FAKE",0) && !find_fragment(l,"Visible",0));
    state.status=CE_RICH_CITATION_ABSENT;source.revision++;update_checked(l,doc,500,theme,&source);assert(find_fragment(l,"引用尚未生成",0));
    ce_citation_cache_free(state.citation);state.citation=citation("Unsupported",CE_CSL_SMALL_CAPS);state.status=CE_RICH_CITATION_VALID;
    source.revision++;update_checked(l,doc,500,theme,&source);assert(find_fragment(l,"此引用的格式暂不支持",0));
    ce_citation_cache_free(state.citation);state.citation=citation("New body bold 中文🙂",CE_CSL_BOLD);source.revision++;
    allocation_count=0;allocation_failure=0;update_checked(l,doc,500,theme,&source);size_t points=allocation_count;
    assert(points>5);generation=ce_rich_layout_generation(l);height=ce_rich_layout_height(l);
    for(size_t failpoint=1;failpoint<=points;failpoint++) {
        source.revision++;allocation_count=0;allocation_failure=failpoint;
        assert(!ce_rich_layout_update_citations(l,doc,500,theme,&source));
        allocation_failure=0;
        assert(ce_rich_layout_generation(l)==generation && ce_rich_layout_height(l)==height);
        assert(find_fragment(l,"New body bold",0) && ce_rich_layout_draw(l,0,0,NULL,0,0));
    }
    printf("controlled citation layout: %zu owned allocation failures preserved prior layout\n",points);
    ce_citation_cache_free(state.citation);ce_document_free(doc);
    doc=document(true,false);state.bibliography=bibliography("flush",false,UINT_MAX,UINT_MAX,columns);source.revision++;
    assert(!ce_rich_layout_update_citations(l,doc,500,theme,&source));assert(ce_rich_layout_generation(l)==generation);
    ce_citation_cache_free(state.bibliography);
    state.bibliography=bibliography("flush",false,1,0,columns);source.revision++;
    allocation_count=0;update_checked(l,doc,340,theme,&source);points=allocation_count;
    generation=ce_rich_layout_generation(l);height=ce_rich_layout_height(l);
    for(size_t failpoint=1;failpoint<=points;failpoint++) {
        source.revision++;allocation_count=0;allocation_failure=failpoint;
        assert(!ce_rich_layout_update_citations(l,doc,340,theme,&source));allocation_failure=0;
        assert(ce_rich_layout_generation(l)==generation && ce_rich_layout_height(l)==height);
        assert(find_fragment(l,"First",0) && ce_rich_layout_draw(l,0,0,NULL,0,0));
    }
    printf("controlled bibliography layout: %zu owned allocation failures preserved prior layout\n",points);
    ce_citation_cache_free(state.bibliography);ce_document_free(doc);
}
static void test_pixels(CeRichLayout *l,SDL_Renderer *renderer,const CeRichTheme *theme) {
    Source state={.bibliography=bibliography("flush",false,1,1,columns),.status=CE_RICH_CITATION_VALID};
    CeRichCitationSource source={100,&state,resolve};CeDocument *doc=document(true,false);
    update_checked(l,doc,570,theme,&source);
    SDL_SetRenderDrawColor(renderer,255,255,255,255);assert(SDL_RenderClear(renderer));
    assert(ce_rich_layout_draw(l,20,20,NULL,0,0));
    SDL_Surface *pixels=SDL_RenderReadPixels(renderer,NULL);assert(pixels);size_t ink=0;
    for(int y=0;y<pixels->h;y++) for(int x=0;x<pixels->w;x++) {
        Uint8 r,g,b,a;assert(SDL_ReadSurfacePixel(pixels,x,y,&r,&g,&b,&a));
        if(r<90 && g<90 && b<90) ink++;
    }
    assert(ink>300);
    const char *path=getenv("CE_RICH_CITATION_SNAPSHOT");if(path && *path) assert(SDL_SaveBMP(pixels,path));
    SDL_DestroySurface(pixels);ce_citation_cache_free(state.bibliography);ce_document_free(doc);
}
static void test_italic_pixels(CeRichLayout *l,SDL_Renderer *renderer,const CeRichTheme *theme) {
    CeDocument *doc=ce_document_new();assert(doc);
    assert(ce_document_import(doc,"<p><em>Readable italic overhang f j</em></p>",CE_FORMAT_HTML,message,sizeof message));
    assert(ce_rich_layout_update(l,doc,900,theme));
    Fragment *f=find_fragment(l,"Readable",0);assert(f && f->italic && !f->texture);
    SDL_FRect first,last;assert(ce_rich_layout_caret(l,0,&first));
    assert(ce_rich_layout_caret(l,ce_document_length(doc),&last) && last.x>first.x);
    assert(ce_rich_layout_hit_test(l,first.x+.1f,first.y+first.h*.5f)==0);
    SDL_SetRenderDrawColor(renderer,255,255,255,255);assert(SDL_RenderClear(renderer));
    assert(ce_rich_layout_draw(l,20,20,NULL,0,0));
    SDL_Surface *reference=TTF_RenderText_Blended(TTF_GetTextFont(f->text),f->text->text,strlen(f->text->text),theme->text);assert(reference);
    assert(reference->w==(int)f->rect.w && reference->h==(int)f->rect.h);
    SDL_Texture *texture=SDL_CreateTextureFromSurface(renderer,reference);assert(texture);
    SDL_FRect where={20+f->rect.x,120+f->rect.y,f->rect.w,f->rect.h};assert(SDL_RenderTexture(renderer,texture,NULL,&where));
    SDL_Surface *pixels=SDL_RenderReadPixels(renderer,NULL);assert(pixels);size_t ink=0;
    for(int y=0;y<reference->h;y++) for(int x=0;x<reference->w;x++) {
        Uint8 r,g,b,a,rr,gg,bb,aa;
        assert(SDL_ReadSurfacePixel(pixels,20+(int)f->rect.x+x,20+(int)f->rect.y+y,&r,&g,&b,&a));
        assert(SDL_ReadSurfacePixel(pixels,20+(int)f->rect.x+x,120+(int)f->rect.y+y,&rr,&gg,&bb,&aa));
        assert(r==rr && g==gg && b==bb && a==aa);ink+=r<100;
    }
    assert(ink>100);SDL_DestroySurface(pixels);SDL_DestroyTexture(texture);SDL_DestroySurface(reference);ce_document_free(doc);
}
static bool draw_italic_row(CeRichLayout *l,CeDocument *doc,size_t index) {
    CeBlockInfo block; SDL_FRect caret;
    assert(ce_document_block_info(doc,index,&block) && ce_rich_layout_caret(l,block.start,&caret));
    SDL_FRect view={0,0,240,caret.h};
    assert(SDL_SetRenderDrawColor(l->renderer,255,255,255,255) && SDL_RenderClear(l->renderer));
    return ce_rich_layout_draw(l,0,-caret.y,&view,block.start,block.end);
}
static void test_visible_italics(SDL_Renderer *renderer,TTF_Font *font,const CeRichTheme *theme) {
    char html[16384]; size_t used=0;
    for(int i=0;i<64;i++) {
        int n=snprintf(html+used,sizeof html-used,"<p><em>Tide%02d 潮水沿着旧堤向海口退去，"
            "巡堤人回身看见晨光里的船帆重新展开，沿岸的码头仍在雾里。</em> 潮位</p>",i);
        assert(n>0 && (size_t)n<sizeof html-used); used+=(size_t)n;
    }
    CeDocument *doc=ce_document_new(); CeRichLayout *l=ce_rich_layout_create(renderer,font);
    assert(doc && l && ce_document_import(doc,html,CE_FORMAT_HTML,message,sizeof message));
    size_t attempts=texture_attempts;
    update_checked(l,doc,1200,theme,NULL);
    assert(l->texture_bytes==0 && texture_attempts==attempts);
    size_t generation=ce_rich_layout_generation(l);
    fail_texture=true;
    assert(!draw_italic_row(l,doc,0) && texture_attempts>attempts);
    fail_texture=false;
    assert(ce_rich_layout_generation(l)==generation);
    /* The cache entry is optional. A visible run must still be painted when
     * allocating its key fails, then the following draw can retain it. */
    allocation_count=0; allocation_failure=1;
    assert(draw_italic_row(l,doc,0));
    allocation_failure=0;
    assert(draw_italic_row(l,doc,0) && l->italic && l->italic->bytes>0);
    attempts=texture_attempts;
    assert(draw_italic_row(l,doc,0) && texture_attempts==attempts);
    /* Without an explicit page, honor the renderer viewport and its clip.
     * Only the cached first row intersects this offset drawing region. */
    SDL_Rect region={20,24,260,140},clip={0,0,240,20},restored;
    assert(SDL_SetRenderViewport(renderer,&region) && SDL_SetRenderClipRect(renderer,&clip));
    assert(ce_rich_layout_draw(l,0,0,NULL,0,0) && texture_attempts==attempts);
    assert(SDL_GetRenderClipRect(renderer,&restored) && !memcmp(&clip,&restored,sizeof clip));
    assert(SDL_SetRenderViewport(renderer,NULL) && SDL_SetRenderClipRect(renderer,NULL));
    assert(draw_italic_row(l,doc,0));
    SDL_Rect page={0,0,240,40};
    SDL_Surface *original=SDL_RenderReadPixels(renderer,&page); assert(original);
    for(size_t i=1;i<64;i++) {
        assert(draw_italic_row(l,doc,i));
        assert(l->italic->bytes<=ITALIC_CACHE_BYTES);
    }
    attempts=texture_attempts;
    assert(draw_italic_row(l,doc,0) && texture_attempts>attempts); /* first run was evicted */
    SDL_Surface *revisited=SDL_RenderReadPixels(renderer,&page);
    assert(revisited && original->format==revisited->format);
    for(int y=0;y<page.h;y++)
        assert(!memcmp((Uint8 *)original->pixels+y*original->pitch,(Uint8 *)revisited->pixels+y*revisited->pitch,
                       (size_t)page.w*SDL_BYTESPERPIXEL(original->format)));
    SDL_DestroySurface(revisited); SDL_DestroySurface(original);

    /* A long UTF-8 key with short visible ink fits a texture but exceeds the
     * retained string limit. Drawing uses a temporary texture on each pass. */
    char long_run[4103]="f";
    for(size_t i=0;i<2050;i++) memcpy(long_run+1+i*2,"\xc2\xa0",2);
    memcpy(long_run+4101,"j",2);
    assert(ce_document_import(doc,long_run,CE_FORMAT_TEXT,message,sizeof message));
    assert(ce_document_style(doc,0,ce_document_length(doc),CE_MARK_ITALIC,NULL,true));
    update_checked(l,doc,24000,theme,NULL);
    Fragment *run=find_fragment(l,"f",0); assert(run && strlen(run->text->text)==strlen(long_run));
    assert(draw_italic_row(l,doc,0));
    attempts=texture_attempts; assert(draw_italic_row(l,doc,0) && texture_attempts>attempts);
    SDL_PropertiesID props=SDL_GetRendererProperties(renderer);
    const char *limit=SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER;
    bool had_limit=SDL_HasProperty(props,limit);
    Sint64 maximum=SDL_GetNumberProperty(props,limit,0);
    assert(SDL_SetNumberProperty(props,limit,64));
    generation=ce_rich_layout_generation(l); attempts=texture_attempts;
    assert(ce_document_insert(doc,0,"f"));
    assert(!ce_rich_layout_update_citations(l,doc,24000,theme,NULL));
    assert(ce_rich_layout_generation(l)==generation && texture_attempts==attempts);
    assert(had_limit?SDL_SetNumberProperty(props,limit,maximum):SDL_ClearProperty(props,limit));
    update_checked(l,doc,24000,theme,NULL);
    ce_rich_layout_destroy(l); ce_document_free(doc);
}
static void test_dense_italic_cache(SDL_Renderer *renderer,TTF_Font *font,const CeRichTheme *theme) {
    /* Every short run has its own text and its neighbors use another color.
     * All 180 natural-size textures together fit within 1 MiB. */
    char html[16384]; size_t used=0;
    for(int row=0;row<12;row++) {
        memcpy(html+used,"<p>",3); used+=3;
        for(int run=0;run<15;run++) {
            int n=snprintf(html+used,sizeof html-used,"<em><span style='color:%s'>%c%c</span></em>",
                           run%2?"#393df3":"#ee2931",'A'+row,'a'+run);
            assert(n>0 && (size_t)n<sizeof html-used); used+=(size_t)n;
        }
        memcpy(html+used,"</p>",5); used+=4;
    }
    CeDocument *doc=ce_document_new(); CeRichLayout *l=ce_rich_layout_create(renderer,font);
    assert(doc && l && ce_document_import(doc,html,CE_FORMAT_HTML,message,sizeof message));
    update_checked(l,doc,720,theme,NULL);
    assert(l->fragment_count==180);
    SDL_FRect page={1,2,727,600},first;
    assert(ce_rich_layout_caret(l,0,&first));
    for(int scale=1;scale<=2;scale++) {
        SDL_Texture *target=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,730*scale,610*scale);
        assert(target && SDL_SetRenderTarget(renderer,target));
        assert(SDL_SetRenderLogicalPresentation(renderer,730,610,SDL_LOGICAL_PRESENTATION_STRETCH));
        assert(ce_rich_layout_draw(l,1,2,&page,0,4));
        size_t attempts=texture_attempts;
        assert(ce_rich_layout_draw(l,1,2,&page,0,4) && texture_attempts==attempts);
        assert(ce_rich_layout_draw(l,1,2-3*first.h,&page,0,4));
        attempts=texture_attempts;
        assert(ce_rich_layout_draw(l,1,2,&page,0,4));
        if(scale==1) assert(texture_attempts==attempts);
        assert(l->italic && l->italic->bytes<=ITALIC_CACHE_BYTES);
        assert(SDL_SetRenderTarget(renderer,NULL)); SDL_DestroyTexture(target);
    }
    ce_rich_layout_destroy(l); ce_document_free(doc);
}
static void test_display_rows(CeRichLayout *l,const CeRichTheme *theme) {
    const char *entries="[{\"sourceItemId\":\"a\",\"number\":1,\"visible\":true,\"rows\":["
        "{\"kind\":\"block\",\"body\":[{\"text\":\"Block heading\",\"format\":1}]},"
        "{\"kind\":\"indent\",\"body\":[{\"text\":\"Indented annotation\",\"format\":0}]},"
        "{\"kind\":\"two-columns\",\"left\":[{\"text\":\"[100]\",\"format\":0}],\"body\":[{\"text\":\"Column body\",\"format\":0}]}]}]";
    Source state={.bibliography=bibliography("none",false,1,0,entries),.status=CE_RICH_CITATION_VALID};
    CeRichCitationSource source={150,&state,resolve};CeDocument *doc=document(true,false);update_checked(l,doc,400,theme,&source);
    Fragment *block=find_fragment(l,"Block",0),*indent=find_fragment(l,"Indented",0),*body=find_fragment(l,"Column",0);
    assert(block && indent && body && indent->rect.x-block->rect.x==40 && body->rect.y>indent->rect.y);
    ce_citation_cache_free(state.bibliography);state.bibliography=bibliography("margin",false,1,0,entries);source.revision++;
    update_checked(l,doc,400,theme,&source);block=find_fragment(l,"Block",0);body=find_fragment(l,"Column",0);
    assert(block && body && block->rect.x==body->rect.x); /* Full-width text starts at margin-mode body origin. */
    ce_citation_cache_free(state.bibliography);ce_document_free(doc);
}

static char *resource(const char *path) {
    FILE *f=fopen(path,"rb");assert(f);assert(!fseek(f,0,SEEK_END));long size=ftell(f);assert(size>=0);rewind(f);
    char *text=malloc((size_t)size+1);assert(text);assert(fread(text,1,(size_t)size,f)==(size_t)size);assert(!fclose(f));
    text[size]=0;return text;
}
static void test_real_styles(CeRichLayout *l,SDL_Renderer *renderer,const CeRichTheme *theme,char **paths) {
    char *en=resource(paths[3]),*zh=resource(paths[4]);
    CeCslXml *en_xml=ce_csl_xml_parse(en,strlen(en),message,sizeof message),*zh_xml=ce_csl_xml_parse(zh,strlen(zh),message,sizeof message);
    assert(en_xml && zh_xml);free(en);free(zh);const CeCslXmlNode *roots[]={en_xml->root,zh_xml->root};
    CeCslLocaleCatalog catalog={roots,2,NULL,0};
    const char *json="{\"items\":[{\"id\":\"a\",\"type\":\"book\",\"title\":\"A long book title about 中文🙂 and readable references that wraps on a narrow screen\","
        "\"author\":[{\"family\":\"Doe\",\"given\":\"Jane\"}],\"issued\":{\"date-parts\":[[2024]]},\"publisher\":\"Example Publisher\"}],"
        "\"citations\":[{\"citationID\":\"c1\",\"citationItems\":[{\"id\":\"a\"}]}]}";
    CeCslInput *input=NULL;assert(ce_csl_input_load(&input,json,strlen(json),message,sizeof message));
    CeDocument *doc=ce_document_new();assert(doc);
    const char *atoms="{\"type\":\"doc\",\"content\":[{\"type\":\"zoteroCitationBlock\",\"attrs\":{\"citationId\":\"c1\"}},{\"type\":\"zoteroEndnoteSection\"}]}";
    assert(ce_document_import(doc,atoms,CE_FORMAT_JSON,message,sizeof message));
    for(size_t i=0;i<3;i++) {
        char *xml=resource(paths[i]);CeCslStyle *style=NULL;
        assert(ce_csl_style_load(&style,xml,strlen(xml),message,sizeof message));free(xml);
        CeCslLocale *locale=ce_csl_locale_new(ce_csl_style_root(style),&catalog,NULL,NULL,message,sizeof message);assert(locale);
        CeCslInput *article=NULL;
        if(i==1) {
            const char *data="{\"items\":[{\"id\":\"a\",\"type\":\"article-journal\",\"title\":\"浏览器导入文献🙂\",\"author\":[{\"family\":\"张\",\"given\":\"三\"}],\"issued\":{\"date-parts\":[[2024]]},\"DOI\":\"10.1000/browser\",\"container-title\":\"测试期刊\",\"volume\":\"12\",\"page\":\"10-20\"}],\"citations\":[{\"citationID\":\"c1\",\"citationItems\":[{\"id\":\"a\"}]}]}";
            assert(ce_csl_input_load(&article,data,strlen(data),message,sizeof message));
        }
        CeCslDocument *rendered=NULL;
        if(!ce_csl_document_build(style,locale,article?article:input,NULL,NULL,&rendered,message,sizeof message)) { fprintf(stderr,"real style: %s\n",message);abort(); }
        Source state={.status=CE_RICH_CITATION_VALID};
        assert(ce_citation_cache_from_citation(&header,"c1",ce_csl_document_citation(rendered,0)->output,NULL,&state.citation,message,sizeof message));
        const CeCslDocumentBibliography *bib=ce_csl_document_bibliography(rendered,0);assert(bib);
        CeCitationCacheBibliographySource item={"a",bib->citation_number,bib->visible,bib->entry};
        assert(ce_citation_cache_from_bibliography(&header,ce_csl_bibliography_entry_options(bib->entry),&item,1,NULL,&state.bibliography,message,sizeof message));
        CeRichCitationSource source={200+i,&state,resolve};float width=i==1?812:350;update_checked(l,doc,width,theme,&source);
        assert(l->row_count==2 && !find_fragment(l,"此引用",0) && !find_fragment(l,"此参考文献",0));
        if(i==0) {
            bool italic=false;for(size_t j=0;j<l->fragment_count;j++)
                if(l->fragments[j].text) italic|=(TTF_GetFontStyle(TTF_GetTextFont(l->fragments[j].text))&TTF_STYLE_ITALIC)!=0;
            assert(italic && ce_csl_bibliography_entry_options(bib->entry)->hanging_indent);
        }
        if(i==1) {
            const CeCitationCacheEntry *entry=ce_citation_cache_entry(state.bibliography,0);assert(entry && entry->row_count==1);
            CeCslOutputString expected={0};assert(ce_csl_output_plain(entry->rows[0].body,&expected,message,sizeof message));
            const float widths[]={812,600,350};
            for(size_t k=0;k<SDL_arraysize(widths);k++) {
                width=widths[k];update_checked(l,doc,width,theme,&source);
                char *drawn=calloc(expected.length+1,1);assert(drawn);size_t used=0;bool wrapped=false;
                float top=l->rows[1].rect.y;
                for(size_t j=0;j<l->fragment_count;j++) {
                    Fragment *f=&l->fragments[j];if(!f->text || f->rect.y<top)continue;
                    assert(f->rect.x+f->rect.w<=width+.01f); /* The browser DOI used to extend past the card. */
                    if(f->rect.x>8.01f) {
                        size_t bytes=strlen(f->text->text);assert(bytes<=expected.length-used);
                        memcpy(drawn+used,f->text->text,bytes);used+=bytes;
                        wrapped|=f->rect.y>top+citation_baseline(l);
                    }
                }
                assert((wrapped || width>600) && used==expected.length && !strcmp(drawn,expected.data));free(drawn);
            }
            ce_csl_output_string_free(&expected);
        }
        if(i==2) {
            Fragment *citation_fragment=NULL;
            for(size_t j=0;j<l->fragment_count;j++) if(l->fragments[j].text) { citation_fragment=&l->fragments[j];break; }
            assert(citation_fragment && TTF_GetFontSize(TTF_GetTextFont(citation_fragment->text))<20);
        }
        ce_citation_cache_free(state.citation);ce_citation_cache_free(state.bibliography);
        ce_csl_document_free(rendered);ce_csl_input_free(article);ce_csl_locale_free(locale);ce_csl_style_free(style);
        SDL_SetRenderDrawColor(renderer,255,255,255,255);assert(SDL_RenderClear(renderer));
        assert(ce_rich_layout_draw(l,20,20,NULL,0,0));
        const char *prefix=getenv("CE_RICH_CITATION_STYLE_SNAPSHOT");
        if(prefix && *prefix) {
            char path[1024];snprintf(path,sizeof path,"%s-%zu.bmp",prefix,i);
            SDL_Surface *pixels=SDL_RenderReadPixels(renderer,NULL);assert(pixels);assert(SDL_SaveBMP(pixels,path));SDL_DestroySurface(pixels);
        }
    }
    ce_document_free(doc);ce_csl_input_free(input);ce_csl_xml_free(en_xml);ce_csl_xml_free(zh_xml);
    puts("actual APA/IEEE/GB document -> controlled cache -> native renderer passed");
}

#include "rich_prefix_checks.inc"

typedef struct {
    CeDocument *doc;
    unsigned images,citations;
} ListSnapshot;
static void check_resolved_node(ListSnapshot *state,const cJSON *snapshot,size_t block) {
    const cJSON *live=ce_document_block_node(state->doc,block);
    assert(live && live!=snapshot && cJSON_Compare(live,snapshot,true));
    const cJSON *attrs=jfield(snapshot,"attrs"),*source_attrs=jfield(live,"attrs");
    const cJSON *tag=jfield(attrs,"tag"),*source_tag=jfield(source_attrs,"tag");
    assert(attrs!=source_attrs && tag && source_tag && tag!=source_tag && tag->valuestring!=source_tag->valuestring);
}
static SDL_Surface *resolve_list_image(void *context,const cJSON *snapshot,char *error,size_t capacity) {
    (void)error; (void)capacity;
    ListSnapshot *state=context; check_resolved_node(state,snapshot,0); state->images++;
    SDL_Surface *surface=SDL_CreateSurface(32,32,SDL_PIXELFORMAT_RGBA32);
    assert(surface && SDL_FillSurfaceRect(surface,NULL,SDL_MapSurfaceRGB(surface,35,90,150)));
    return surface;
}
static CeRichCitationStatus resolve_list_citation(void *context,const cJSON *snapshot,const CeCitationCache **out,
                                                  char *error,size_t capacity) {
    (void)error; (void)capacity;
    ListSnapshot *state=context; check_resolved_node(state,snapshot,2); state->citations++;
    *out=NULL; return CE_RICH_CITATION_ABSENT;
}
static size_t snapshot_calls,snapshot_failure;
static void *snapshot_malloc(size_t bytes) { return ++snapshot_calls==snapshot_failure?NULL:malloc(bytes); }
static void test_list_snapshot(SDL_Renderer *renderer,TTF_Font *font,const CeRichTheme *theme) {
    const char *json="{\"type\":\"doc\",\"content\":[{\"type\":\"orderedList\",\"attrs\":{\"start\":9},\"content\":["
        "{\"type\":\"listItem\",\"content\":[{\"type\":\"image\",\"attrs\":{\"src\":\"notelab-asset:a.png\",\"tag\":\"潮\\\"\"}},"
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"another paragraph\"}]},"
        "{\"type\":\"bulletList\",\"content\":[{\"type\":\"listItem\",\"content\":[{\"type\":\"zoteroCitationBlock\","
        "\"attrs\":{\"citationId\":\"c1\",\"tag\":\"legacy\\\\海\"}}]}]}]},"
        "{\"type\":\"listItem\",\"content\":[]},{\"type\":\"listItem\",\"content\":[{\"type\":\"paragraph\","
        "\"content\":[{\"type\":\"text\",\"text\":\"last\"}]}]}]}]}";
    CeDocument *doc=ce_document_new();
    CeRichLayout *layout=ce_rich_layout_create(renderer,font); assert(doc && layout);
    assert(ce_document_import(doc,json,CE_FORMAT_JSON,message,sizeof message) && ce_document_block_count(doc)==4);
    ListSnapshot state={.doc=doc}; CeRichImageSource images={1,&state,resolve_list_image};
    CeRichCitationSource citations={1,&state,resolve_list_citation}; ce_rich_layout_set_images(layout,&images);
    update_checked(layout,doc,320,theme,&citations);
    assert(state.images==1 && state.citations==1);
    const char *markers[]={"9.",NULL,"•","11."};
    assert(!find_fragment(layout,"10.",0)); /* The empty list item still advances the next ordinal. */
    for(size_t i=0;i<SDL_arraysize(markers);i++) {
        if(!markers[i]) continue;
        CeBlockInfo b; SDL_FRect caret;
        Fragment *marker=find_fragment(layout,markers[i],0); assert(marker && !find_fragment(layout,markers[i],1));
        assert(ce_document_block_info(doc,i,&b) && ce_rich_layout_caret(layout,b.start,&caret));
        assert(marker->rect.y==caret.y && marker->rect.x<caret.x);
    }
    /* A failed allocation while preparing a resolver's snapshot preserves
     * the displayed revision, even when an earlier atom already resolved. */
    cJSON_Hooks hooks={snapshot_malloc,free}; cJSON_InitHooks(&hooks);
    snapshot_calls=0;
    update_checked(layout,doc,220,theme,&citations);
    size_t points=snapshot_calls;
    update_checked(layout,doc,320,theme,&citations);
    size_t generation=ce_rich_layout_generation(layout);
    for(size_t point=1;point<=points;point++) {
        snapshot_calls=0; snapshot_failure=point;
        assert(!ce_rich_layout_update_citations(layout,doc,220,theme,&citations));
        snapshot_failure=0;
        assert(ce_rich_layout_generation(layout)==generation && layout->width==320);
    }
    cJSON_InitHooks(NULL); update_checked(layout,doc,220,theme,&citations);
    size_t length=ce_document_length(doc);
    SDL_Surface *before=prefix_pixels(layout,length); ce_document_free(doc);
    SDL_Surface *after=prefix_pixels(layout,length);
    assert(before->format==after->format && before->w==after->w && before->h==after->h);
    for(int y=0;y<before->h;y++)
        assert(!memcmp((Uint8*)before->pixels+y*before->pitch,(Uint8*)after->pixels+y*after->pitch,
                       (size_t)before->w*SDL_BYTESPERPIXEL(before->format)));
    SDL_DestroySurface(before); SDL_DestroySurface(after); ce_rich_layout_destroy(layout);
}
static SDL_Surface *wide_list_image(void *ctx,const cJSON *node,char *problem,size_t cap) {
    (void)ctx; (void)node; (void)problem; (void)cap;
    SDL_Surface *s=SDL_CreateSurface(64,1,SDL_PIXELFORMAT_RGBA32);
    assert(s && SDL_FillSurfaceRect(s,NULL,SDL_MapSurfaceRGB(s,0,120,160))); return s;
}
static void test_visible_list_marker(SDL_Renderer *renderer,TTF_Font *font,const CeRichTheme *theme) {
    const char *json="{\"type\":\"doc\",\"content\":[{\"type\":\"orderedList\",\"attrs\":{\"start\":8},"
        "\"content\":[{\"type\":\"listItem\",\"content\":[{\"type\":\"image\",\"attrs\":{\"src\":\"notelab-asset:line.png\"}}]}]},"
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"After\"}]}]}";
    CeDocument *doc=ce_document_new(); assert(doc && ce_document_import(doc,json,CE_FORMAT_JSON,message,sizeof message));
    CeRichImageSource images={1,NULL,wide_list_image};
    CeRichLayout *l=ce_rich_layout_create(renderer,font); assert(l);
    ce_rich_layout_set_images(l,&images); update_checked(l,doc,220,theme,NULL);
    Fragment *label=find_fragment(l,"8.",0); assert(label);
    int top=(int)(label->rect.y+label->rect.h/2);
    SDL_Rect strip={(int)label->rect.x,top,(int)label->rect.w,(int)(label->rect.h/2)};
    assert(SDL_SetRenderDrawColor(renderer,255,255,255,255) && SDL_RenderClear(renderer));
    assert(ce_rich_layout_draw(l,0,0,NULL,0,0));
    SDL_Surface *expected=SDL_RenderReadPixels(renderer,&strip); assert(expected);
    /* The 1px photo has left the viewport, but its number still has ink. */
    bool ink=false;
    for(int y=0;y<expected->h && !ink;y++) for(int x=0;x<expected->w;x++) {
        Uint8 r,g,b,a; assert(SDL_ReadSurfacePixel(expected,x,y,&r,&g,&b,&a));
        if(r<120) { ink=true; break; }
    }
    assert(ink && SDL_RenderClear(renderer));
    strip.y=0;
    SDL_FRect view; SDL_RectToFRect(&strip,&view);
    assert(ce_rich_layout_draw(l,0,(float)-top,&view,0,0));
    SDL_Surface *actual=SDL_RenderReadPixels(renderer,&strip); assert(actual);
    compare_pixels(expected,actual); ce_rich_layout_destroy(l); ce_document_free(doc);
}
static SDL_Surface *budget_image(void *context,const cJSON *image,char *problem,size_t capacity) {
    (void)context; (void)problem; (void)capacity;
    const char *src=jstr(jfield(image,"attrs"),"src");
    int width=strstr(src,"small")?32:1024;
    int height=strstr(src,"near")?1023:width;
    SDL_Surface *surface=SDL_CreateSurface(width,height,SDL_PIXELFORMAT_RGBA32);
    assert(surface && SDL_FillSurfaceRect(surface,NULL,SDL_MapSurfaceRGB(surface,230,20,30)));
    return surface;
}
static void test_single_line_glyph_atlas(SDL_Renderer *renderer,TTF_Font *font,const CeRichTheme *theme) {
    CeDocument *doc=ce_document_new();
    CeRichLayout *layout=ce_rich_layout_create(renderer,font);
    char line[1024]; memset(line,'x',sizeof line-1); line[sizeof line-1]=0;
    assert(doc && layout && ce_document_insert(doc,0,line));
    SDL_FRect view={0,0,180,60};
    update_checked(layout,doc,20000,theme,NULL);
    assert(layout->row_count==1 && ce_rich_layout_draw(layout,0,0,&view,0,0));
    TTF_TextEngine *engine=layout->engine; assert(engine);
    for(int i=0;layout->engine_bytes<ENGINE_REUSE_BYTES;i++) {
        assert(i<16 && ce_document_insert(doc,ce_document_length(doc),"x"));
        update_checked(layout,doc,20000,theme,NULL);
        assert(layout->engine==engine && ce_rich_layout_draw(layout,0,0,&view,0,0));
    }
    /* No rows are shared. Once the visible submissions use up the allowance,
     * the next edit drops this atlas before drawing can create a new one. */
    assert(ce_document_insert(doc,0,"y")); update_checked(layout,doc,20000,theme,NULL);
    assert(!layout->engine && ce_rich_layout_draw(layout,0,0,&view,0,0));
    assert(ce_document_style(doc,0,ce_document_length(doc),CE_MARK_BOLD,NULL,true));
    update_checked(layout,doc,20000,theme,NULL); assert(ce_rich_layout_draw(layout,0,0,&view,0,0));
    assert(ce_document_style(doc,0,ce_document_length(doc),CE_MARK_BOLD,NULL,false));
    update_checked(layout,doc,20000,theme,NULL); assert(!layout->engine);
    ce_rich_layout_destroy(layout); ce_document_free(doc);
}
static SDL_Surface *copy_photo(void *context,const cJSON *image,char *problem,size_t capacity) {
    (void)image; (void)problem; (void)capacity; return SDL_DuplicateSurface(context);
}
static void test_scrolled_image_allocation(SDL_Renderer *renderer,TTF_Font *font,const CeRichTheme *theme) {
    const char *json="{\"type\":\"doc\",\"content\":[{\"type\":\"image\",\"attrs\":{\"src\":\"notelab-asset:photo.png\",\"width\":680}}]}";
    CeDocument *doc=ce_document_new(); assert(doc && ce_document_import(doc,json,CE_FORMAT_JSON,message,sizeof message));
    SDL_Surface *photo=SDL_CreateSurface(80,400,SDL_PIXELFORMAT_ARGB8888); assert(photo);
    SDL_Rect band={0,155,80,5};
    assert(SDL_FillSurfaceRect(photo,NULL,SDL_MapSurfaceRGBA(photo,31,76,57,205)));
    assert(SDL_FillSurfaceRect(photo,&band,SDL_MapSurfaceRGBA(photo,235,173,63,229)));
    CeRichImageSource images={1,photo,copy_photo};
    CeRichLayout *layout=ce_rich_layout_create(renderer,font); assert(layout);
    ce_rich_layout_set_images(layout,&images); update_checked(layout,doc,680,theme,NULL);
    SDL_Texture *original=SDL_CreateTextureFromSurface(renderer,photo);
    SDL_Texture *page=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_TARGET,136,80);
    assert(original && page && SDL_SetRenderTarget(renderer,page));
    SDL_FRect dest={0,-1297.75f,680,3400},view={0,0,136,80};
    assert(SDL_SetRenderDrawColor(renderer,243,235,214,255) && SDL_RenderClear(renderer));
    assert(SDL_RenderTexture(renderer,original,NULL,&dest));
    SDL_Surface *expected=SDL_RenderReadPixels(renderer,NULL); assert(expected);
    /* A full 680x3400 intermediate would request over 9 MB for this strip. */
    int limit=image_scale_mode(renderer)==IMAGE_SCALE_NATIVE?FRAME_UNLIMITED:FRAME_LIMITED;
    assert(SDL_RenderClear(renderer));
    SDL_SetAtomicInt(&frame_limit,limit);
    bool ok=ce_rich_layout_draw(layout,0,dest.y,&view,0,0) && SDL_FlushRenderer(renderer);
    int result=SDL_SetAtomicInt(&frame_limit,FRAME_UNLIMITED);
    assert(ok && result==limit);
    SDL_Surface *actual=SDL_RenderReadPixels(renderer,NULL); assert(actual);
    compare_pixels(expected,actual); assert(SDL_SetRenderTarget(renderer,NULL));
    SDL_DestroyTexture(page); SDL_DestroyTexture(original); ce_rich_layout_destroy(layout);
    SDL_DestroySurface(photo); ce_document_free(doc);
}
static void test_italic_image_budget(SDL_Renderer *renderer,TTF_Font *font,const CeRichTheme *theme) {
    const char *p="{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"f\",\"marks\":[{\"type\":\"italic\"}]}]}";
    const char *large="{\"type\":\"image\",\"attrs\":{\"src\":\"notelab-asset:full.png\",\"width\":48}}";
    const char *small="{\"type\":\"image\",\"attrs\":{\"src\":\"notelab-asset:small.png\",\"width\":32}}";
    const char *near="{\"type\":\"image\",\"attrs\":{\"src\":\"notelab-asset:near.png\",\"width\":48}}";
    CeRichImageSource images={1,NULL,budget_image};
    for(int italic_first=0;italic_first<=1;italic_first++) {
        /* The budget check can fail after the unchanged italic was staged
         * in a shared prefix, or in a tail displaced by the taller image. */
        char json[512];
        snprintf(json,sizeof json,"{\"type\":\"doc\",\"content\":[%s,%s,%s]}",
                 italic_first?p:large,italic_first?large:small,italic_first?small:p);
        CeDocument *doc=ce_document_new();
        CeRichLayout *l=ce_rich_layout_create(renderer,font),*previous=ce_rich_layout_create(renderer,font);
        assert(doc && l && previous && ce_document_import(doc,json,CE_FORMAT_JSON,message,sizeof message));
        ce_rich_layout_set_images(l,&images); ce_rich_layout_set_images(previous,&images);
        update_checked(l,doc,200,theme,NULL); update_checked(previous,doc,200,theme,NULL);
        size_t generation=ce_rich_layout_generation(l),length=ce_document_length(doc);
        size_t replacement=italic_first?2:1;
        assert(ce_document_replace_block_json(doc,replacement,large));
        assert(!ce_rich_layout_update_citations(l,doc,200,theme,NULL) && *ce_rich_layout_error(l));
        assert(ce_rich_layout_generation(l)==generation);
        compare_prefix_layout(l,previous,length);
        ce_rich_layout_destroy(previous);

        /* Leave exactly one 4 KiB image scanline for natural text. Use a new
         * color so the first draw actually asks the renderer for a texture. */
        assert(ce_document_replace_block_json(doc,replacement,near));
        CeBlockInfo italic;
        assert(ce_document_block_info(doc,italic_first?0:2,&italic));
        assert(ce_document_style(doc,italic.start,italic.end,CE_MARK_COLOR,"#d41a32",true));
        update_checked(l,doc,200,theme,NULL);
        assert(l->texture_bytes==MAX_TEXTURE_BYTES-4096);
        generation=ce_rich_layout_generation(l);
        assert(SDL_SetRenderDrawColor(renderer,255,255,255,255) && SDL_RenderClear(renderer));
        fail_texture=true;
        assert(!ce_rich_layout_draw(l,0,0,NULL,0,0));
        fail_texture=false;
        /* Even the image following a failed italic run must be painted. */
        Fragment *img=&l->fragments[italic_first?2:0];
        assert(img->texture);
        SDL_Rect center={(int)(img->rect.x+img->rect.w/2),(int)(img->rect.y+img->rect.h/2),1,1};
        SDL_Surface *pixel=SDL_RenderReadPixels(renderer,&center); Uint8 r,g,b,a;
        assert(pixel && SDL_ReadSurfacePixel(pixel,0,0,&r,&g,&b,&a) && r==230 && g==20 && b==30);
        SDL_DestroySurface(pixel);
        assert(ce_rich_layout_generation(l)==generation && ce_rich_layout_draw(l,0,0,NULL,0,0));
        assert(l->italic && l->italic->bytes>0 && l->italic->bytes<=4096);
        ce_rich_layout_destroy(l); ce_document_free(doc);
    }
}

int main(int argc,char **argv) {
    SDL_free_func original_free;
    SDL_GetOriginalMemoryFunctions(&original_malloc,&original_calloc,&original_realloc,&original_free);
    assert(SDL_SetMemoryFunctions(frame_malloc,frame_calloc,frame_realloc,original_free));
    assert(argc==3 || argc==8);assert(SDL_SetEnvironmentVariable(SDL_GetEnvironment(),"SDL_VIDEODRIVER","dummy",true));
    assert(SDL_Init(SDL_INIT_VIDEO));assert(TTF_Init());
    SDL_Window *window=SDL_CreateWindow("controlled citation renderer",1200,1000,0);assert(window);
    SDL_Renderer *renderer=SDL_CreateRenderer(window,"software");assert(renderer);
    TTF_Font *font=TTF_OpenFont(argv[1],20),*emoji=TTF_OpenFont(argv[2],20);assert(font && emoji);
    CeRichLayout *layout=ce_rich_layout_create(renderer,font);assert(layout);ce_rich_layout_set_fallback(layout,emoji);
    CeRichTheme theme=ce_rich_theme_default(false);
    test_citation(layout,&theme);test_bibliography(layout,&theme);test_status_and_atomic(layout,&theme);test_pixels(layout,renderer,&theme);
    test_italic_pixels(layout,renderer,&theme);test_display_rows(layout,&theme);
    test_visible_italics(renderer,font,&theme);test_dense_italic_cache(renderer,font,&theme);
    test_italic_image_budget(renderer,font,&theme);
    test_scrolled_image_allocation(renderer,font,&theme);
    test_single_line_glyph_atlas(renderer,font,&theme);
    test_list_snapshot(renderer,font,&theme);
    test_long_paragraph_viewport(layout,&theme);
    test_long_fallback_measurement(renderer,font,emoji,&theme);
    test_visible_list_marker(renderer,font,&theme);
    test_prefix_edits(layout,&theme);test_prefix_failure(layout,&theme);
    test_suffix_edits(layout,&theme);test_suffix_boundaries(layout,&theme);
    test_edit_between_citations(layout,&theme);
    test_wrapped_paragraph_edits(layout,&theme);
    test_shifted_image(renderer,font,emoji);
    if(argc==8) test_real_styles(layout,renderer,&theme,argv+3);
    ce_rich_layout_destroy(layout);TTF_CloseFont(font);TTF_CloseFont(emoji);
    SDL_DestroyRenderer(renderer);SDL_DestroyWindow(window);TTF_Quit();SDL_Quit();
    puts("controlled citation renderer: fonts, Unicode, columns, hanging/spacing, atom geometry, ownership and pixels passed");return 0;
}
