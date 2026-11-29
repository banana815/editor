#include "rich_layout.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static CeDocument *load(const char *s,CeFormat format) {
    CeDocument *d=ce_document_new(); char message[256]; assert(d);
    if(!ce_document_import(d,s,format,message,sizeof message)) { fprintf(stderr,"%s\n",message); abort(); }
    return d;
}
static void update(CeRichLayout *l,CeDocument *d,float width,const CeRichTheme *theme) {
    if(!ce_rich_layout_update(l,d,width,theme)) { fprintf(stderr,"Layout failed: %s\n",ce_rich_layout_error(l)); abort(); }
}
static void count_rect(const SDL_FRect *r,void *context) {
    size_t *count=context; assert(isfinite(r->x) && isfinite(r->y) && r->w>0 && r->h>0); (*count)++;
}
static void test_geometry(CeRichLayout *l,const CeRichTheme *theme) {
    CeDocument *d=load("<h1>Heading</h1><p>A e\xcc\x81 中文 <strong>bold</strong> "
                      "<em>italic</em> <u>underlined</u> tail words to wrap and wrap again</p>",CE_FORMAT_HTML);
    update(l,d,180,theme);
    SDL_FRect heading,body,base,combining;
    assert(ce_rich_layout_caret(l,0,&heading));
    assert(ce_rich_layout_caret(l,8,&body));
    assert(heading.h>body.h && body.y>heading.y);
    assert(ce_rich_layout_caret(l,10,&base));
    assert(ce_rich_layout_caret(l,11,&combining));
    assert(base.x==combining.x && base.y==combining.y);
    assert(ce_rich_layout_hit_test(l,base.x+.2f,base.y+base.h/2)==10);
    assert(ce_rich_layout_hit_test(l,-100,-100)==0);
    assert(!ce_rich_layout_caret(l,ce_document_length(d)+1,&body));
    size_t rects=0;
    ce_rich_layout_selection_rects(l,8,ce_document_length(d),count_rect,&rects);
    assert(rects>1);
    float narrow=ce_rich_layout_height(l);
    size_t generation=ce_rich_layout_generation(l);
    update(l,d,180,theme);
    assert(generation==ce_rich_layout_generation(l));
    update(l,d,600,theme);
    assert(ce_rich_layout_height(l)<narrow && ce_rich_layout_generation(l)==generation+1);
    CeDocument *bad=load("مرحبا",CE_FORMAT_TEXT);
    generation=ce_rich_layout_generation(l);
    assert(!ce_rich_layout_update(l,bad,600,theme));
    assert(strstr(ce_rich_layout_error(l),"bidirectional"));
    assert(ce_rich_layout_generation(l)==generation);
    assert(ce_rich_layout_caret(l,10,&base));
    ce_document_free(bad);
    ce_document_free(d);
}
static void test_wrap_and_empty(CeRichLayout *l,const CeRichTheme *theme) {
    CeDocument *d=load("",CE_FORMAT_TEXT); update(l,d,200,theme);
    SDL_FRect p; assert(ce_rich_layout_caret(l,0,&p)); assert(p.h>0);
    SDL_FRect row,next,edge;
    assert(ce_rich_layout_row_rect(l,0,true,&row) && row.w==0 && row.y==p.y && row.h==p.h);
    assert(!ce_rich_layout_row_rect(l,1,false,&row) && !ce_rich_layout_row_rect(NULL,0,false,&row));
    assert(ce_rich_layout_hit_test(l,1000,1000)==0);
    ce_document_free(d);
    char text[10001]; memset(text,'x',sizeof text-1); text[sizeof text-1]=0;
    d=load(text,CE_FORMAT_TEXT); update(l,d,100,theme);
    assert(ce_rich_layout_row_rect(l,0,false,&row) && row.w>0);
    size_t wrap=ce_rich_layout_hit_test(l,1000,row.y+row.h/2);
    assert(wrap>0 && wrap<strlen(text));
    assert(ce_rich_layout_row_rect(l,wrap,true,&edge) && edge.x==row.x && edge.y==row.y && edge.w==row.w);
    assert(ce_rich_layout_row_rect(l,wrap,false,&next) && next.y==row.y+row.h);
    assert(ce_rich_layout_caret_affinity(l,wrap,true,&p) && p.x==edge.x+edge.w && p.y==edge.y);
    assert(ce_rich_layout_caret(l,wrap,&p) && p.x==next.x && p.y==next.y);
    assert(ce_rich_layout_caret(l,5000,&p));
    assert(p.y>0 && isfinite(p.y) && p.x<110);
    assert(ce_rich_layout_caret(l,10000,&p));
    assert(ce_rich_layout_row_rect(l,10000,false,&row) && row.y==p.y && row.h==p.h);
    assert(p.y+p.h<=ce_rich_layout_height(l));
    assert(ce_rich_layout_hit_test(l,1000,1e9f)==10000);
    ce_document_free(d);
    d=load("<p>a<br>b<br></p><p></p><p>中文标点，测试。</p>",CE_FORMAT_HTML);
    update(l,d,70,theme);
    SDL_FRect a,b;
    assert(ce_rich_layout_caret(l,0,&a) && ce_rich_layout_caret(l,2,&b) && b.y>a.y);
    assert(ce_rich_layout_caret(l,4,&a) && a.y>b.y);
    assert(ce_rich_layout_row_rect(l,4,true,&row) && row.w==0 && row.y==a.y);
    const char *text_start=ce_document_text(d),*cjk=strstr(text_start,"中文"); assert(cjk);
    size_t offset=(size_t)(cjk-text_start);
    assert(ce_rich_layout_row_rect(l,offset,true,&next) && next.w>0 && next.y>=row.y+row.h);
    assert(ce_rich_layout_row_rect(l,offset+1,false,&edge) && edge.x==next.x && edge.y==next.y);
    ce_document_free(d);
}
static void test_lists_atoms_alignment(CeRichLayout *l,const CeRichTheme *theme) {
    CeDocument *d=load("<p style=\"text-align: right\">right</p><p style=\"text-align: center\">center</p>"
                      "<ol start=\"7\"><li><p>item</p><ul><li><p>nested</p></li></ul></li></ol>"
                      "<div data-type=\"zoteroCitationBlock\" endnotenumber=\"1\" author=\"Author\" title=\"中文 Title\" note=\"Quoted text\"></div>"
                      "<div data-type=\"zoteroEndnoteSection\" style=\"apa\" entriesjson=\"[{&quot;title&quot;:&quot;Book title&quot;}]\"></div>",CE_FORMAT_HTML);
    update(l,d,300,theme);
    SDL_FRect right,center,item,nested,atom;
    assert(ce_rich_layout_caret(l,0,&right) && right.x>150);
    assert(ce_rich_layout_caret(l,6,&center) && center.x>50 && center.x<right.x);
    assert(ce_rich_layout_caret(l,13,&item));
    assert(ce_rich_layout_caret(l,18,&nested) && nested.x>item.x);
    CeBlockInfo info;
    assert(ce_document_block_info(d,4,&info));
    assert(ce_rich_layout_caret(l,info.start,&atom) && atom.h>nested.h);
    assert(ce_rich_layout_hit_test(l,atom.x+2,atom.y+2)==info.start);
    assert(ce_rich_layout_hit_test(l,299,atom.y+2)==info.end);
    size_t selected=0;
    ce_rich_layout_selection_rects(l,info.start,info.end,count_rect,&selected);
    assert(selected==1);
    ce_document_free(d); /* The cached layout must not retain borrowed strings. */
}
static void test_pixels(CeRichLayout *l,SDL_Renderer *renderer,const CeRichTheme *theme) {
    CeDocument *d=load("<h1>Heading</h1><p><strong>Bold</strong> <em>Italic</em> <u>Underline</u></p>"
                      "<p><span style=\"color: #ff0000\">RED</span> <a href=\"https://example.com\">LINK</a> "
                      "<mark data-color=\"#ffff00\">HIGHLIGHT</mark></p>",CE_FORMAT_HTML);
    update(l,d,580,theme);
    SDL_SetRenderDrawColor(renderer,255,255,255,255); assert(SDL_RenderClear(renderer));
    SDL_Rect clip={0,0,620,450}; assert(SDL_SetRenderClipRect(renderer,&clip));
    SDL_SetRenderDrawColor(renderer,1,2,3,4);
    SDL_FRect viewport={5,5,600,420};
    assert(ce_rich_layout_draw(l,10,10,&viewport,0,0));
    SDL_Rect restored; assert(SDL_GetRenderClipRect(renderer,&restored));
    assert(!memcmp(&clip,&restored,sizeof clip));
    Uint8 r,g,b,a; assert(SDL_GetRenderDrawColor(renderer,&r,&g,&b,&a));
    assert(r==1 && g==2 && b==3 && a==4);
    SDL_Surface *surface=SDL_RenderReadPixels(renderer,NULL); assert(surface);
    size_t red=0,yellow=0,blue=0,ink=0;
    for(int y=0;y<surface->h;y++) for(int x=0;x<surface->w;x++) {
        assert(SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a));
        if(r>200 && g<80 && b<80) red++;
        if(r>230 && g>210 && b<90) yellow++;
        if(b>120 && b>r+40 && b>g+30) blue++;
        if(r<100 && g<100 && b<100) ink++;
    }
    assert(red>10 && yellow>100 && blue>10 && ink>100);
    const char *plain=ce_document_text(d), *under=strstr(plain,"Underline");
    assert(under);
    SDL_FRect left,right;
    assert(ce_rich_layout_caret(l,(size_t)(under-plain),&left));
    assert(ce_rich_layout_caret(l,(size_t)(under-plain)+9,&right));
    size_t longest=0;
    for(int py=(int)left.y+10;py<(int)(left.y+left.h)+10;py++) {
        size_t colored=0;
        for(int px=(int)left.x+10;px<(int)right.x+10;px++) {
            assert(SDL_ReadSurfacePixel(surface,px,py,&r,&g,&b,&a));
            if(r<100 && g<100 && b<100) colored++;
        }
        if(colored>longest) longest=colored;
    }
    assert((float)longest>(right.x-left.x)*.7f); /* Actual underline pixels. */
    const char *snapshot=getenv("CE_RICH_TEST_SNAPSHOT");
    if(snapshot && *snapshot) assert(SDL_SaveBMP(surface,snapshot));
    SDL_DestroySurface(surface); ce_document_free(d);
}
static void test_emoji(CeRichLayout *layout,TTF_Font *emoji,const CeRichTheme *theme) {
    const char *samples[]={"🙂","👍🏽","👩‍💻","👨‍👩‍👧‍👦","🇨🇳"};
    assert(TTF_FontHasGlyph(emoji,0x1f642));
    for(size_t i=0;i<sizeof samples/sizeof samples[0];i++) {
        CeDocument *doc=load(samples[i],CE_FORMAT_TEXT);
        update(layout,doc,300,theme);
        size_t bytes=strlen(samples[i]);
        assert(ce_rich_layout_step(layout,0,1)==bytes);
        assert(ce_rich_layout_step(layout,bytes,-1)==0);
        SDL_FRect left,right;
        assert(ce_rich_layout_caret(layout,0,&left) && ce_rich_layout_caret(layout,bytes,&right));
        /* A full ZWJ family must form one emoji, not four separated members. */
        assert(right.x-left.x>10 && right.x-left.x<40);
        assert(ce_document_style(doc,0,bytes,CE_MARK_BOLD,NULL,true));
        update(layout,doc,300,theme);
        assert(ce_rich_layout_caret(layout,bytes,&right) && right.x-left.x<40);
        assert(ce_rich_layout_draw(layout,0,0,NULL,0,bytes));
        ce_document_free(doc);
    }
}
static void test_writing_decorations(CeRichLayout *layout,SDL_Renderer *renderer) {
    CeDocument *doc=load("<p><code>    </code><del>    </del><span data-notelab-comment=\"1\">    </span>"
                         "<span data-notelab-footnote=\"note\">    </span></p>",CE_FORMAT_HTML);
    assert(ce_document_length(doc)==16);
    for (int dark=0;dark<=1;dark++) {
        CeRichTheme theme=ce_rich_theme_default(dark);
        Uint8 paper=dark ? 25 : 255;
        update(layout,doc,450,&theme);
        assert(SDL_SetRenderClipRect(renderer,NULL));
        SDL_SetRenderDrawColor(renderer,paper,paper,paper,255); assert(SDL_RenderClear(renderer));
        assert(ce_rich_layout_draw(layout,0,0,NULL,0,0));
        SDL_Surface *surface=SDL_RenderReadPixels(renderer,NULL); assert(surface);
        int first[4]={0},rows[4]={0};
        for (size_t i=0;i<4;i++) {
            SDL_FRect left,right;
            assert(ce_rich_layout_caret(layout,4*i,&left) && ce_rich_layout_caret(layout,4*i+4,&right));
            assert(right.x>left.x && right.y==left.y);
            int x=(int)((left.x+right.x)/2);
            for (int y=(int)left.y;y<(int)(left.y+left.h);y++) {
                Uint8 r,g,b,a; assert(SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a));
                if (r!=paper || g!=paper || b!=paper) {
                    if (!rows[i]) first[i]=y;
                    rows[i]++;
                }
            }
        }
        if (rows[0]<=8 || rows[2]<=8 || !rows[1] || rows[1]>3 || !rows[3] || rows[3]>3 || first[1]>=first[3])
            fprintf(stderr,"theme %d: code/strike/comment/footnote pixel rows %d/%d/%d/%d, strike and underline at %d/%d\n",
                    dark,rows[0],rows[1],rows[2],rows[3],first[1],first[3]);
        assert(rows[0]>8 && rows[2]>8); /* Code chip and comment pill. */
        assert(rows[1]>0 && rows[1]<=3 && rows[3]>0 && rows[3]<=3 && first[1]<first[3]);
        SDL_DestroySurface(surface);
    }
    ce_document_free(doc);
}
static SDL_Surface *resolve_test_image(void *context,const struct cJSON *image,char *error,size_t capacity) {
    (void)image; (void)error; (void)capacity; (*(unsigned *)context)++;
    SDL_Surface *surface=SDL_CreateSurface(100,50,SDL_PIXELFORMAT_RGBA32);
    assert(surface && SDL_FillSurfaceRect(surface,NULL,SDL_MapSurfaceRGB(surface,230,20,30))); return surface;
}
static void test_longform(CeRichLayout *l,SDL_Renderer *renderer,const CeRichTheme *theme) {
    CeDocument *d=load("{\"type\":\"doc\",\"content\":[{\"type\":\"image\",\"attrs\":{\"src\":\"notelab-asset:test.png\",\"width\":60,\"caption\":\"A caption\"}},{\"type\":\"blockquote\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"quote\"}]}]},{\"type\":\"codeBlock\",\"content\":[{\"type\":\"text\",\"text\":\"a\\nb\"}]},{\"type\":\"horizontalRule\"}]}",CE_FORMAT_JSON);
    unsigned calls=0; CeRichImageSource images={1,&calls,resolve_test_image}; ce_rich_layout_set_images(l,&images);
    update(l,d,240,theme); assert(calls==1); update(l,d,240,theme); assert(calls==1);
    SDL_SetRenderClipRect(renderer,NULL); SDL_SetRenderDrawColor(renderer,255,255,255,255); assert(SDL_RenderClear(renderer));
    assert(ce_rich_layout_draw(l,0,0,NULL,0,0));
    SDL_Surface *pixels=SDL_RenderReadPixels(renderer,NULL); assert(pixels); Uint8 r,g,b,a;
    assert(SDL_ReadSurfacePixel(pixels,30,15,&r,&g,&b,&a) && r>200 && g<50 && b<50);
    assert(SDL_ReadSurfacePixel(pixels,70,15,&r,&g,&b,&a) && r==255 && g==255 && b==255);
    SDL_DestroySurface(pixels);
    size_t selected=0; ce_rich_layout_selection_rects(l,0,3,count_rect,&selected); assert(selected==1);
    SDL_FRect before,after; assert(ce_rich_layout_caret(l,10,&before)); assert(ce_rich_layout_caret(l,12,&after));
    assert(after.y>before.y); /* code newline remains editable geometry */
    images.revision++; ce_rich_layout_set_images(l,&images); update(l,d,240,theme); assert(calls==2);
    assert(ce_document_replace_block_json(d,0,"{\"type\":\"image\",\"attrs\":{\"src\":\"notelab-asset:test.png\",\"width\":200}}"));
    update(l,d,240,theme); assert(calls==3);
    SDL_SetRenderDrawColor(renderer,255,255,255,255); assert(SDL_RenderClear(renderer)); assert(ce_rich_layout_draw(l,0,0,NULL,0,0));
    pixels=SDL_RenderReadPixels(renderer,NULL); assert(pixels);
    assert(SDL_ReadSurfacePixel(pixels,160,15,&r,&g,&b,&a) && r>200 && g<50 && b<50); SDL_DestroySurface(pixels);
    ce_rich_layout_set_images(l,NULL); update(l,d,240,theme); assert(calls==3); /* explicit placeholder */
    ce_document_free(d);
}
static void test_paper_typography(CeRichLayout *l,SDL_Renderer *renderer) {
    CeDocument *d=load("<p>Ink 墨</p><p>Second</p>",CE_FORMAT_HTML);
    const SDL_Color expected[]={{35,44,52,255},{58,46,36,255},{31,49,40,255},{225,229,234,255}};
    SDL_SetRenderClipRect(renderer,NULL);
    for(unsigned i=0;i<4;i++) {
        CeRichTheme theme=ce_rich_theme_for_paper(i);
        assert(!memcmp(&theme.text,&expected[i],sizeof theme.text));
        update(l,d,320,&theme);
        SDL_SetRenderDrawColor(renderer,100,120,140,255); assert(SDL_RenderClear(renderer));
        assert(ce_rich_layout_draw(l,0,0,NULL,0,0));
        SDL_Rect region={0,0,100,100}; SDL_Surface *s=SDL_RenderReadPixels(renderer,&region);
        assert(s); unsigned solid=0;
        for(int y=0;y<s->h;y++) for(int x=0;x<s->w;x++) {
            Uint8 r,g,b,a; assert(SDL_ReadSurfacePixel(s,x,y,&r,&g,&b,&a));
            if(r==theme.text.r && g==theme.text.g && b==theme.text.b) ++solid;
        }
        assert(solid>8); SDL_DestroySurface(s);
    }
    CeRichTheme theme=ce_rich_theme_for_paper(3);
    float normal=ce_rich_layout_height(l);
    ce_rich_layout_set_line_height(l,1.55f); size_t gen=ce_rich_layout_generation(l);
    update(l,d,320,&theme); assert(ce_rich_layout_generation(l)==gen);
    ce_rich_layout_set_line_height(l,.4f); update(l,d,320,&theme);
    float tight=ce_rich_layout_height(l); assert(tight<normal);
    ce_rich_layout_set_line_height(l,1.3f); update(l,d,320,&theme); assert(ce_rich_layout_generation(l)==gen+1);
    ce_rich_layout_set_line_height(l,4); update(l,d,320,&theme);
    float tall=ce_rich_layout_height(l); assert(tall>normal);
    ce_rich_layout_set_line_height(l,2); update(l,d,320,&theme); assert(ce_rich_layout_generation(l)==gen+2);
    SDL_FRect before,after; assert(ce_rich_layout_caret(l,2,&before));
    ce_rich_layout_set_font_size(l,26);
    assert(!ce_rich_layout_update(l,d,0,&theme));
    assert(ce_rich_layout_caret(l,2,&after) && after.x==before.x && after.h==before.h);
    update(l,d,320,&theme); assert(ce_rich_layout_caret(l,2,&after) && after.h>before.h && after.x>before.x);
    assert(ce_rich_layout_hit_test(l,after.x+.1f,after.y+after.h/2)==2);
    ce_document_free(d);
}
static void test_table(CeRichLayout *l,SDL_Renderer *renderer) {
    CeDocument *d=load("| Left | Right |\n| --- | ---: |\n"
                       "| a **long** cell with words to wrap | 中文 |",CE_FORMAT_MARKDOWN);
    for (int dark=0;dark<=1;++dark) {
        CeRichTheme theme=ce_rich_theme_default(dark!=0);
        update(l,d,120,&theme);
        float narrow=ce_rich_layout_height(l);
        update(l,d,320,&theme);
        SDL_FRect grid;
        assert(ce_rich_layout_row_rect(l,0,false,&grid) && grid.w==320 && grid.h>40);
        assert(ce_rich_layout_height(l)<narrow && ce_rich_layout_step(l,0,1)==3);
        assert(ce_rich_layout_step(l,3,-1)==0 && ce_rich_layout_hit_test(l,319,grid.h-2)==3);
        size_t rects=0;
        ce_rich_layout_selection_rects(l,0,3,count_rect,&rects); assert(rects==1);
        assert(SDL_SetRenderDrawColor(renderer,255,255,255,255) && SDL_RenderClear(renderer));
        assert(ce_rich_layout_draw(l,0,0,NULL,0,0));
        SDL_Surface *s=SDL_RenderReadPixels(renderer,NULL); assert(s);
        Uint8 r,g,b,a;
        assert(SDL_ReadSurfacePixel(s,2,2,&r,&g,&b,&a) && r==theme.atom_background.r && g==theme.atom_background.g);
        assert(SDL_ReadSurfacePixel(s,0,4,&r,&g,&b,&a) && r==theme.atom_border.r && b==theme.atom_border.b);
        SDL_DestroySurface(s);
    }
    ce_document_free(d);
}
int main(int argc,char **argv) {
#ifdef _MSC_VER
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
#endif
    assert(argc==2 || argc==3);
    assert(SDL_SetEnvironmentVariable(SDL_GetEnvironment(),"SDL_VIDEODRIVER","dummy",true));
    assert(SDL_Init(SDL_INIT_VIDEO)); assert(TTF_Init());
    SDL_Window *window=SDL_CreateWindow("rich layout tests",640,480,0); assert(window);
    SDL_Renderer *renderer=SDL_CreateRenderer(window,"software"); assert(renderer);
    TTF_Font *font=TTF_OpenFont(argv[1],20); assert(font);
    CeRichLayout *layout=ce_rich_layout_create(renderer,font); assert(layout);
    CeRichTheme theme=ce_rich_theme_default(false);
    TTF_Font *emoji=argc==3?TTF_OpenFont(argv[2],20):NULL;
    if(argc==3) { assert(emoji); ce_rich_layout_set_fallback(layout,emoji); test_emoji(layout,emoji,&theme); }
    test_geometry(layout,&theme);
    test_table(layout,renderer);
    test_wrap_and_empty(layout,&theme);
    test_lists_atoms_alignment(layout,&theme);
    assert(ce_rich_layout_draw(layout,0,0,NULL,0,0));
    test_pixels(layout,renderer,&theme); test_longform(layout,renderer,&theme);
    test_writing_decorations(layout,renderer);
    test_paper_typography(layout,renderer);
    assert(TTF_GetFontStyle(font)==TTF_STYLE_NORMAL && TTF_GetFontSize(font)==20);
    ce_rich_layout_destroy(layout); TTF_CloseFont(font); if(emoji) TTF_CloseFont(emoji);
    SDL_DestroyRenderer(renderer); SDL_DestroyWindow(window); TTF_Quit(); SDL_Quit();
    puts("rich layout tests passed");
    return 0;
}
