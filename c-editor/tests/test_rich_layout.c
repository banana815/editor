#include "rich_layout.h"
#include "text_raster.h"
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
static void test_cluster_sequence(CeRichLayout *layout,TTF_Font *font,const CeRichTheme *theme) {
    const char unit[]="河岸 office e\xcc\x81，風。 ";
    char body[96*(sizeof unit-1)+1];
    for(size_t i=0;i<sizeof body-1;i+=sizeof unit-1) memcpy(body+i,unit,sizeof unit-1);
    body[sizeof body-1]=0;
    CeDocument *doc=load(body,CE_FORMAT_TEXT);
    TTF_Text *reference=TTF_CreateText(NULL,font,body,0); assert(reference);
    int width,height; assert(TTF_GetTextSize(reference,&width,&height));
    update(layout,doc,(float)width+128,theme);
    for(int i=0;i<(int)sizeof body-1;i++) {
        TTF_SubString sub; SDL_FRect caret;
        assert(TTF_GetTextSubString(reference,i,&sub) && sub.length>0);
        assert(ce_rich_layout_step(layout,(size_t)i,1)==(size_t)(sub.offset+sub.length));
        assert(ce_rich_layout_step(layout,(size_t)i+1,-1)==(size_t)sub.offset);
        assert(ce_rich_layout_caret(layout,(size_t)i,&caret) && caret.x==sub.rect.x);
    }
    TTF_DestroyText(reference); ce_document_free(doc);
}
static void test_wrap_and_empty(CeRichLayout *l,const CeRichTheme *theme) {
    CeDocument *d=load("",CE_FORMAT_TEXT); update(l,d,200,theme);
    SDL_FRect p; assert(ce_rich_layout_caret(l,0,&p)); assert(p.h>0);
    SDL_FRect row,next,edge;
    assert(ce_rich_layout_row_rect(l,0,true,&row) && row.w==0 && row.y==p.y && row.h==p.h);
    assert(!ce_rich_layout_row_rect(l,1,false,&row) && !ce_rich_layout_row_rect(NULL,0,false,&row));
    assert(ce_rich_layout_hit_test(l,1000,1000)==0);
    ce_document_free(d);
    /* Empty editable blocks can omit content in TipTap JSON. Both encodings
     * must measure the same writing row, including the first row of a draft. */
    const char *kinds[]={"paragraph","heading","codeBlock"};
    for(size_t i=0;i<SDL_arraysize(kinds);i++) {
        SDL_FRect caret[2];
        float height[2];
        for(int form=0;form<2;form++) {
            char json[192];
            snprintf(json,sizeof json,"{\"type\":\"doc\",\"content\":[{\"type\":\"%s\"%s}]}",kinds[i],
                     form?",\"content\":[]":"");
            d=load(json,CE_FORMAT_JSON); update(l,d,200,theme);
            assert(ce_rich_layout_caret(l,0,&caret[form]));
            height[form]=ce_rich_layout_height(l);
            ce_document_free(d);
        }
        assert(height[0]==height[1] && caret[0].x==caret[1].x && caret[0].h==caret[1].h);
    }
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
static void test_block_spacing(CeRichLayout *layout,const CeRichTheme *theme) {
    CeDocument *doc=load("<h1>A</h1><h2>B</h2><p>C</p><p>D</p><h2>E</h2>"
        "<ul><li><p>F</p><ul><li><p>G</p></li></ul></li><li><p>H</p></li></ul>"
        "<p>I</p>",CE_FORMAT_HTML);
    update(layout,doc,300,theme);
    SDL_FRect rows[9];
    float gap[8];
    assert(ce_document_block_count(doc)==SDL_arraysize(rows));
    for(size_t i=0;i<SDL_arraysize(rows);i++) {
        CeBlockInfo block;
        assert(ce_document_block_info(doc,i,&block));
        assert(ce_rich_layout_caret(layout,block.start,&rows[i]));
        if(i) gap[i-1]=rows[i].y-rows[i-1].y-rows[i-1].h;
    }
    assert(rows[0].y==0);
    assert(gap[3]>gap[2] && gap[2]>gap[1]); /* More space before a section than after its heading. */
    assert(gap[0]<gap[3] && gap[0]>gap[1]); /* A subheading stays near its parent. */
    assert(gap[5]>0 && gap[5]<gap[2] && fabsf(gap[5]-gap[6])<.01f);
    assert(gap[7]>gap[6]); /* Nested and sibling items read as a continuous list. */
    assert(fabsf(ce_rich_layout_height(layout)-(rows[8].y+rows[8].h))<.01f);
    ce_document_free(doc);
}

static SDL_Rect row_ink(SDL_Surface *surface,SDL_FRect row) {
    int left=surface->w,right=-1,top=surface->h,bottom=-1;
    for(int y=(int)row.y;y<(int)(row.y+row.h);y++) for(int x=0;x<80;x++) {
        Uint8 r,g,b,a;
        assert(SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a));
        if(r<100 && g<100 && b<100) {
            left=SDL_min(left,x); right=SDL_max(right,x); top=SDL_min(top,y); bottom=SDL_max(bottom,y);
        }
    }
    assert(right>=left && bottom>=top);
    return (SDL_Rect){left,top,right-left+1,bottom-top+1};
}
static void save_rect(const SDL_FRect *r,void *context) { *(SDL_FRect *)context=*r; }

static void test_line_spacing(CeRichLayout *l,SDL_Renderer *renderer,const CeRichTheme *base) {
    CeDocument *doc=load("<p>Hg<br>Hg</p>",CE_FORMAT_HTML);
    CeRichTheme theme=*base;
    SDL_Rect ink[3]; float advance[3];
    for(int i=0;i<3;i++) {
        theme.line_spacing=i-1;
        update(l,doc,200,&theme);
        SDL_FRect first,second,selection={0};
        assert(ce_rich_layout_caret(l,0,&first) && ce_rich_layout_caret(l,3,&second));
        advance[i]=second.y-first.y;
        assert(first.h==advance[i] && second.h==first.h && ce_rich_layout_height(l)==second.y+second.h);
        assert(ce_rich_layout_hit_test(l,0,second.y-.25f)<3 &&
               ce_rich_layout_hit_test(l,0,second.y+.25f)==3);
        ce_rich_layout_selection_rects(l,3,4,save_rect,&selection);
        assert(selection.y==second.y && selection.h==second.h && selection.w>0);
        size_t generation=ce_rich_layout_generation(l);
        update(l,doc,200,&theme); assert(ce_rich_layout_generation(l)==generation);
        SDL_SetRenderClipRect(renderer,NULL); SDL_SetRenderDrawColor(renderer,255,255,255,255);
        assert(SDL_RenderClear(renderer) && ce_rich_layout_draw(l,0,0,NULL,0,0));
        SDL_Surface *surface=SDL_RenderReadPixels(renderer,NULL); assert(surface);
        ink[i]=row_ink(surface,first);
        SDL_Rect next=row_ink(surface,second);
        assert(ink[i].w==next.w && ink[i].h==next.h && next.y-ink[i].y==advance[i]);
        SDL_DestroySurface(surface);
    }
    assert(advance[0]<advance[1] && advance[1]<advance[2]);
    for(int i=1;i<3;i++) assert(ink[i].x==ink[0].x && ink[i].y==ink[0].y &&
                                  ink[i].w==ink[0].w && ink[i].h==ink[0].h);
    printf("Body line advances %.0f / %.0f / %.0f with unchanged %dx%d glyph ink\n",
           advance[0],advance[1],advance[2],ink[0].w,ink[0].h);
    /* A soft-wrap boundary has two visual affinities. The leading row changes
     * its vertical position with spacing, but all three modes wrap at the same
     * character and keep the preceding row's trailing caret and hit target. */
    ce_document_free(doc);
    doc=load("ff gg hh ii jj kk ll mm nn",CE_FORMAT_TEXT);
    size_t boundary=0;
    for(int spacing=-1;spacing<=1;spacing++) {
        theme.line_spacing=spacing; update(l,doc,52,&theme);
        size_t at=1; SDL_FRect after,before;
        for(;at<ce_document_length(doc);at++) {
            assert(ce_rich_layout_caret_affinity(l,at,false,&after) &&
                   ce_rich_layout_caret_affinity(l,at,true,&before));
            if(after.y>before.y) break;
        }
        assert(at<ce_document_length(doc) && before.y+before.h==after.y && before.x>after.x);
        if(!boundary) boundary=at;
        assert(at==boundary && ce_rich_layout_hit_test(l,after.x,after.y+.25f)==at);
        SDL_FRect mark={0};
        ce_rich_layout_selection_rects(l,at,at+1,save_rect,&mark);
        assert(mark.y==after.y && mark.h==after.h);
    }
    size_t generation=ce_rich_layout_generation(l);
    theme.line_spacing=2;
    assert(!ce_rich_layout_update(l,doc,200,&theme) && ce_rich_layout_generation(l)==generation);
    ce_document_free(doc);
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
static void test_prose_wrap(CeRichLayout *l,const CeRichTheme *theme) {
    /* Measure the would-be full line with the actual shaped font. Check both
     * caret affinities and pointer hits at the chosen soft-wrap boundary. */
    const struct { const char *text,*fits,*first_line; } cases[]={
        {"甲乙丙，丁戊","甲乙丙","甲乙"},
        {"甲乙《丙丁》戊","甲乙《","甲乙"},
        {"甲乙丙丁。”后文","甲乙丙丁。","甲乙丙"},
        {"AB 中文编辑器","AB 中文","AB 中文"},
        {"甲乙“Note Lab”写作","甲乙“","甲乙"},
        {"one two three","one tw","one "}
    };
    for(size_t i=0;i<SDL_arraysize(cases);i++) {
        CeDocument *d=load(cases[i].text,CE_FORMAT_TEXT);
        update(l,d,1000,theme);
        SDL_FRect limit; assert(ce_rich_layout_caret(l,strlen(cases[i].fits),&limit));
        update(l,d,limit.x+0.25f,theme);
        size_t boundary=strlen(cases[i].first_line);
        SDL_FRect trailing,leading;
        assert(ce_rich_layout_caret_affinity(l,boundary,true,&trailing));
        assert(ce_rich_layout_caret(l,boundary,&leading));
        assert(trailing.y==0 && leading.y>trailing.y);
        assert(ce_rich_layout_hit_test(l,1000,trailing.y+trailing.h/2)==boundary);
        assert(ce_rich_layout_hit_test(l,0,leading.y+leading.h/2)==boundary);
        ce_document_free(d);
    }
    /* Opening quotes have positive left bearings. Alternating styles add
     * run edges. The measured row, including italic textures, must fit even
     * when the initial cluster-width estimate would spill over the margin. */
    CeDocument *styled=load("<p>“如果有空，就留下来坐一会儿。”她说。"
        "午后的光落在 <em>Note Lab</em> 手记上，窗外是<strong>旧城</strong>的一角："
        "桥、<em>运河</em>、咖啡馆，还有坐在树荫下翻书的人们。</p>",CE_FORMAT_HTML);
    const float widths[]={1,32,79,138,253,760};
    for(size_t i=0;i<SDL_arraysize(widths);i++) {
        update(l,styled,widths[i],theme);
        size_t start=0;
        while(start<ce_document_length(styled)) {
            SDL_FRect left,right;
            assert(ce_rich_layout_caret(l,start,&left));
            size_t end=ce_rich_layout_hit_test(l,10000,left.y+left.h/2);
            assert(end>start && ce_rich_layout_caret_affinity(l,end,true,&right));
            assert(right.x<=widths[i] || end==ce_rich_layout_step(l,start,1));
            start=end;
        }
        assert(ce_rich_layout_draw(l,0,0,NULL,0,0));
    }
    ce_document_free(styled);
    CeDocument *d=load("《e\xcc\x81》，甲",CE_FORMAT_TEXT);
    update(l,d,1,theme);
    size_t offset=strlen("《");
    assert(ce_rich_layout_step(l,offset,1)==offset+3);
    assert(ce_rich_layout_step(l,offset+3,-1)==offset);
    assert(ce_rich_layout_hit_test(l,1000,1e9f)==ce_document_length(d));
    ce_document_free(d);
}

static void test_navigation_boundaries(CeRichLayout *l,const CeRichTheme *theme) {
    CeDocument *d=load("<p></p><h2>章</h2><p></p><p>AéBCDEFGHIJKLMNOP</p><p></p>",CE_FORMAT_HTML);
    update(l,d,65,theme);
    size_t n=ce_document_length(d);
    bool wrapped=false;
    for(size_t at=0;at<n;) {
        size_t next=ce_rich_layout_step(l,at,1);
        assert(next>at && next<=n && ce_rich_layout_step(l,next,-1)==at);
        SDL_FRect caret,trailing;
        assert(ce_rich_layout_caret(l,at,&caret) && ce_rich_layout_caret_affinity(l,at,true,&trailing));
        assert(ce_rich_layout_hit_test(l,caret.x+.1f,caret.y+caret.h*.5f)==at);
        if(trailing.y<caret.y) {
            assert(trailing.x>caret.x && ce_rich_layout_hit_test(l,trailing.x+1,trailing.y+trailing.h*.5f)==at);
            wrapped=true;
        }
        for(size_t byte=at+1;byte<next;byte++) {
            SDL_FRect inside;
            assert(ce_rich_layout_caret(l,byte,&inside) && inside.x==caret.x && inside.y==caret.y);
            assert(ce_rich_layout_step(l,byte,-1)==at && ce_rich_layout_step(l,byte,1)==next);
        }
        at=next;
    }
    assert(wrapped && ce_rich_layout_step(l,0,-1)==0 && ce_rich_layout_step(l,n,1)==n);
    SDL_FRect first,heading,last;
    assert(ce_rich_layout_caret(l,0,&first) && ce_rich_layout_caret(l,1,&heading));
    float gap=heading.y-first.y-first.h;
    assert(gap>0 && ce_rich_layout_hit_test(l,0,first.y+first.h+.25f*gap)==0);
    assert(ce_rich_layout_hit_test(l,0,heading.y-.25f*gap)==1);
    assert(ce_rich_layout_caret(l,n,&last) && ce_rich_layout_hit_test(l,0,last.y+last.h)==n);
    ce_document_free(d);
}
static void test_prose_run_edges(CeRichLayout *layout,TTF_Font *font,const CeRichTheme *theme) {
    /* Split an unbroken kerned word between A and V. Each visual row must
     * have the same bearings and hit cells as its own independently shaped text. */
    const char word[]="AVAVAVAV";
    CeDocument *doc=load(word,CE_FORMAT_TEXT);
    int width,height;
    assert(TTF_GetStringSize(font,word,3,&width,&height));
    update(layout,doc,(float)width+.5f,theme);
    for(size_t start=0;start<sizeof word-1;) {
        SDL_FRect leading,trailing;
        assert(ce_rich_layout_caret(layout,start,&leading));
        size_t end=ce_rich_layout_hit_test(layout,1000,leading.y+leading.h/2);
        assert(end>start);
        if(start==0) assert(end==3);
        TTF_Text *reference=TTF_CreateText(NULL,font,word+start,end-start); assert(reference);
        assert(TTF_GetTextSize(reference,&width,&height));
        assert(ce_rich_layout_caret_affinity(layout,end,true,&trailing));
        assert(trailing.x==width && trailing.y==leading.y);
        for(size_t i=start;i<end;i++) {
            TTF_SubString sub; SDL_FRect caret,selection={0};
            assert(TTF_GetTextSubString(reference,(int)(i-start),&sub));
            assert(ce_rich_layout_caret(layout,i,&caret) && caret.x==sub.rect.x);
            ce_rich_layout_selection_rects(layout,i,i+1,save_rect,&selection);
            assert(selection.x==caret.x && selection.w==sub.rect.w);
            assert(ce_rich_layout_hit_test(layout,caret.x+selection.w*.25f,caret.y+caret.h/2)==i);
        }
        TTF_DestroyText(reference); start=end;
    }
    ce_document_free(doc);

    /* Justifying a mixed-style row adds space only at the two ASCII blanks.
     * The next word starts a fresh row and the final row keeps its own width. */
    doc=load("<p>AV <em>To</em> WAVE</p>",CE_FORMAT_HTML);
    update(layout,doc,500,theme);
    SDL_FRect edge;
    assert(ce_rich_layout_caret(layout,6,&edge));
    float available=edge.x+4.5f;
    update(layout,doc,available,theme);
    SDL_FRect natural[6]={0},last;
    for(size_t i=0;i<6;i++)
        ce_rich_layout_selection_rects(layout,i,i+1,save_rect,&natural[i]);
    assert(ce_rich_layout_caret_affinity(layout,6,true,&edge));
    assert(ce_rich_layout_caret(layout,ce_document_length(doc),&last) && last.y>edge.y);
    float stretch=(available-edge.x)/2;
    assert(stretch>0 && ce_document_set_alignment(doc,0,0,"justify"));
    update(layout,doc,available,theme);
    TTF_Text *space=TTF_CreateText(NULL,font," ",1);
    TTF_SubString blank;
    assert(space && TTF_GetTextSubString(space,0,&blank));
    for(size_t i=0;i<6;i++) {
        SDL_FRect got={0};
        ce_rich_layout_selection_rects(layout,i,i+1,save_rect,&got);
        assert(got.x==natural[i].x+(i>2?stretch:0));
        assert(got.w==(i==2 || i==5?fmaxf(2,blank.rect.w+stretch):natural[i].w));
        assert(ce_rich_layout_hit_test(layout,got.x+got.w*.25f,got.y+got.h/2)==i);
    }
    assert(ce_rich_layout_caret_affinity(layout,6,true,&edge) && edge.x==available);
    SDL_FRect final;
    assert(ce_rich_layout_caret(layout,ce_document_length(doc),&final) && SDL_RectsEqualFloat(&last,&final));
    TTF_DestroyText(space); ce_document_free(doc);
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
static void test_dense_text(CeRichLayout *layout,SDL_Renderer *renderer,const CeRichTheme *theme,bool emoji) {
    CeDocument *doc=load("<p><span style=\"color: #dd2010\">春日 Glyphs</span></p>"
        "<p><em><span style=\"color: #2030dd\">“斜体” f/j — W., ‘river’ ! 花</span></em> <span style=\"color: #168635\">🙂</span></p>",CE_FORMAT_HTML);
    update(layout,doc,394,theme);
    const char *plain=ce_document_text(doc);
    size_t offset=(size_t)(strstr(plain,"花")-plain);
    SDL_FRect before; assert(ce_rich_layout_caret(layout,offset,&before));
    size_t hit=ce_rich_layout_hit_test(layout,before.x+3,before.y+before.h*.5f);
    size_t generation=ce_rich_layout_generation(layout);
    assert(hit==offset);
    size_t ink_1x[3]={0};
    SDL_Surface *reference=NULL;
    for(int scale=1;scale<=2;scale++) {
        int width=420,height=110;
        SDL_Texture *target=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,width*scale,height*scale);
        assert(target && SDL_SetRenderTarget(renderer,target));
        assert(SDL_SetRenderLogicalPresentation(renderer,width,height,SDL_LOGICAL_PRESENTATION_STRETCH));
        assert(fabsf(ce_text_pixel_density(renderer)-scale)<.01f);
        assert(SDL_SetRenderDrawColor(renderer,255,255,255,255) && SDL_RenderClear(renderer));
        SDL_Rect clip={10,6,398,90}; SDL_FRect viewport={4,3,410,100};
        assert(SDL_SetRenderClipRect(renderer,&clip));
        assert(ce_rich_layout_draw(layout,14,8,&viewport,0,0));
        SDL_Rect restored; assert(SDL_GetRenderClipRect(renderer,&restored) && !memcmp(&clip,&restored,sizeof clip));
        assert(SDL_SetRenderClipRect(renderer,NULL));
        SDL_Surface *pixels=SDL_RenderReadPixels(renderer,NULL); assert(pixels && pixels->w==width*scale && pixels->h==height*scale);
        size_t counts[3]={0},subpixel_edges=0;
        for(int y=0;y<pixels->h;y++) for(int x=0;x<pixels->w;x++) {
            Uint8 r,g,b,a; assert(SDL_ReadSurfacePixel(pixels,x,y,&r,&g,&b,&a));
            if(x<clip.x*scale || x>=(clip.x+clip.w)*scale || y<clip.y*scale || y>=(clip.y+clip.h)*scale)
                assert(r==255 && g==255 && b==255);
            if(r>g+70 && r>b+70) {
                counts[0]++;
                if(scale==2 && x%2==0 && y<(before.y+8)*scale) {
                    Uint8 nr,ng,nb,na; assert(SDL_ReadSurfacePixel(pixels,x+1,y,&nr,&ng,&nb,&na));
                    if(abs((int)ng-g)>16) subpixel_edges++;
                }
            }
            if(b>r+70 && b>g+70) counts[1]++;
            if(g>r+50 && g>b+50) counts[2]++;
        }
        for(int i=0;i<(emoji?3:2);i++) {
            assert(counts[i]>12);
            if(scale==1) ink_1x[i]=counts[i];
            else assert(counts[i]>2*ink_1x[i] && counts[i]<7*ink_1x[i]);
        }
        if(scale==2) {
            /* The stock software atlas distorts synthetic italic bearings.
             * Compare coverage to the corrected 1x blended-surface reference. */
            double dot=0,left_energy=0,right_energy=0;
            for(int y=0;y<height;y++) for(int x=0;x<width;x++) {
                Uint8 r,g,b,a; assert(SDL_ReadSurfacePixel(reference,x,y,&r,&g,&b,&a));
                double left=SDL_max(0,(int)b-r),right=0;
                for(int dy=0;dy<2;dy++) for(int dx=0;dx<2;dx++) {
                    assert(SDL_ReadSurfacePixel(pixels,2*x+dx,2*y+dy,&r,&g,&b,&a));
                    right+=.25*SDL_max(0,(int)b-r);
                }
                dot+=left*right; left_energy+=left*left; right_energy+=right*right;
            }
            assert(left_energy>0 && right_energy>0 && dot/sqrt(left_energy*right_energy)>.80);
            /* Nearest-upscaled 1x glyphs repeat both pixels of each pair. */
            assert(subpixel_edges>15);
            const char *snapshot=getenv("CE_RICH_DENSE_SNAPSHOT");
            if(snapshot && *snapshot) assert(SDL_SavePNG(pixels,snapshot));
        }
        SDL_FRect after;
        assert(ce_rich_layout_caret(layout,offset,&after) && !memcmp(&before,&after,sizeof after));
        assert(ce_rich_layout_hit_test(layout,after.x+3,after.y+after.h*.5f)==hit);
        assert(ce_rich_layout_generation(layout)==generation);
        if(scale==1) reference=pixels;
        else SDL_DestroySurface(pixels);
        assert(SDL_SetRenderTarget(renderer,NULL)); SDL_DestroyTexture(target);
    }
    SDL_DestroySurface(reference); ce_document_free(doc);
}
static CeRichCitationStatus fail_citation(void *context,const struct cJSON *node,
    const CeCitationCache **cache,char *error,size_t capacity) {
    (void)node; (void)cache;
    ++*(int *)context; SDL_strlcpy(error,"resolver failure",capacity);
    return CE_RICH_CITATION_ERROR;
}
static void test_font_reuse(CeRichLayout *layout,TTF_Font *base,TTF_Font *emoji,const CeRichTheme *theme) {
    CeDocument *doc=load("<p>Latin <em>斜体</em> 🙂</p>",CE_FORMAT_HTML);
    update(layout,doc,300,theme);
    CeDocument *candidate=load("<p>Latin <em>斜体</em> <strong>粗体</strong> 🙂</p>"
        "<div data-type=\"zoteroCitationBlock\" author=\"A\" title=\"B\"></div>",CE_FORMAT_HTML);
    int calls=0; CeRichCitationSource failure={1,&calls,fail_citation};
    size_t generation=ce_rich_layout_generation(layout),end=ce_document_length(doc);
    SDL_FRect before,after; assert(ce_rich_layout_caret(layout,end,&before));
    assert(!ce_rich_layout_update_citations(layout,candidate,300,theme,&failure));
    assert(calls==1 && generation==ce_rich_layout_generation(layout));
    assert(ce_rich_layout_draw(layout,0,0,NULL,0,0));
    assert(ce_rich_layout_caret(layout,end,&after) && !memcmp(&before,&after,sizeof after));

    float size=TTF_GetFontSize(base);
    assert(TTF_SetFontSize(base,size+4)); update(layout,doc,300,theme);
    assert(ce_rich_layout_caret(layout,end,&after) && after.x>before.x && after.h>before.h);
    assert(TTF_SetFontSize(base,size)); update(layout,doc,300,theme);
    assert(ce_rich_layout_caret(layout,end,&after) && !memcmp(&before,&after,sizeof after));
    if(emoji) {
        TTF_Font *substitute=TTF_CopyFont(emoji); assert(substitute);
        ce_rich_layout_set_fallback(layout,substitute); update(layout,doc,300,theme);
        generation=ce_rich_layout_generation(layout);
        assert(TTF_SetFontSize(substitute,size+1)); update(layout,doc,300,theme);
        assert(ce_rich_layout_generation(layout)==generation+1);
        ce_rich_layout_set_fallback(layout,emoji); update(layout,doc,300,theme);
        TTF_CloseFont(substitute);
    }
    ce_document_free(candidate); ce_document_free(doc);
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
static SDL_Surface *duplicate_test_image(void *context,const struct cJSON *image,char *error,size_t capacity) {
    (void)image; (void)error; (void)capacity; return SDL_DuplicateSurface(context);
}
static void test_scrolled_image_pixels(CeRichLayout *layout,SDL_Renderer *renderer,const CeRichTheme *theme) {
    /* Full SDL texture rendering is the reference for sampler phase, alpha
     * blending and clip coordinates, including on a scaled render target. */
    SDL_Surface *photo=SDL_CreateSurface(127,397,SDL_PIXELFORMAT_RGBA32); assert(photo);
    for(int y=0;y<photo->h;y++) for(int x=0;x<photo->w;x++) {
        Uint8 *px=(Uint8*)photo->pixels+y*photo->pitch+x*4;
        px[0]=(Uint8)(3*x+5*y); px[1]=(Uint8)(7*y); px[2]=(x/3+y/7)%2?233:13; px[3]=(Uint8)(x+3*y);
    }
    SDL_Texture *reference=SDL_CreateTextureFromSurface(renderer,photo); assert(reference);
    CeRichImageSource images={1,photo,duplicate_test_image};
    ce_rich_layout_set_images(layout,&images);
    CeDocument *doc=load("{\"type\":\"doc\",\"content\":[{\"type\":\"image\",\"attrs\":{\"src\":\"notelab-asset:photo.png\",\"width\":249}}]}",CE_FORMAT_JSON);
    SDL_Texture *target=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,300,180);
    assert(target && SDL_SetRenderTarget(renderer,target));
    SDL_Rect vp={7,9,180,100},clip={5,3,139,81},combined;
    SDL_FRect view={13,9,143,67};
    SDL_Rect requested={13,9,143,67};
    assert(SDL_GetRectIntersection(&clip,&requested,&combined));
    const struct { float width,scale; } cases[]={{249,1},{127,1},{103.75f,2},{103.75f,1.25f}};
    for(size_t i=0;i<SDL_arraysize(cases);i++) {
        assert(SDL_SetRenderScale(renderer,cases[i].scale,cases[i].scale) && SDL_SetRenderViewport(renderer,&vp));
        float w=cases[i].width,h=w*photo->h/photo->w;
        update(layout,doc,w,theme);
        SDL_FRect dest={-6.5f,-h*.45625f,w,h};
        assert(SDL_SetRenderDrawColor(renderer,221,213,209,191) && SDL_RenderClear(renderer));
        assert(SDL_SetRenderClipRect(renderer,&combined) && SDL_RenderTexture(renderer,reference,NULL,&dest));
        assert(SDL_SetRenderViewport(renderer,NULL)); SDL_Surface *expected=SDL_RenderReadPixels(renderer,NULL); assert(expected);
        assert(SDL_SetRenderViewport(renderer,&vp) && SDL_RenderClear(renderer) && SDL_SetRenderClipRect(renderer,&clip));
        assert(ce_rich_layout_draw(layout,dest.x,dest.y,&view,0,0));
        SDL_Rect restored; assert(SDL_GetRenderClipRect(renderer,&restored) && SDL_RectsEqual(&clip,&restored));
        assert(SDL_SetRenderViewport(renderer,NULL)); SDL_Surface *actual=SDL_RenderReadPixels(renderer,NULL);
        assert(actual && expected->w==actual->w && expected->h==actual->h && expected->format==actual->format);
        for(int y=0;y<actual->h;y++) assert(!memcmp((Uint8*)actual->pixels+y*actual->pitch,
            (Uint8*)expected->pixels+y*expected->pitch,(size_t)actual->w*SDL_BYTESPERPIXEL(actual->format)));
        SDL_DestroySurface(actual); SDL_DestroySurface(expected);
    }
    assert(SDL_SetRenderTarget(renderer,NULL)); SDL_DestroyTexture(target); SDL_DestroyTexture(reference);
    ce_rich_layout_set_images(layout,NULL); ce_document_free(doc); SDL_DestroySurface(photo);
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
    CeBlockInfo quote; assert(ce_document_block_info(d,1,&quote));
    assert(ce_document_insert(d,quote.end," more"));
    update(l,d,240,theme); assert(calls==1); /* The opening image stays decoded. */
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
    test_font_reuse(layout,font,emoji,&theme);
    test_geometry(layout,&theme);
    test_cluster_sequence(layout,font,&theme);
    test_table(layout,renderer);
    test_wrap_and_empty(layout,&theme);
    test_prose_wrap(layout,&theme);
    test_prose_run_edges(layout,font,&theme);
    test_navigation_boundaries(layout,&theme);
    test_block_spacing(layout,&theme);
    test_line_spacing(layout,renderer,&theme);
    test_lists_atoms_alignment(layout,&theme);
    assert(ce_rich_layout_draw(layout,0,0,NULL,0,0));
    test_pixels(layout,renderer,&theme); test_dense_text(layout,renderer,&theme,emoji!=NULL); test_longform(layout,renderer,&theme);
    test_scrolled_image_pixels(layout,renderer,&theme);
    assert(SDL_SetRenderScale(renderer,1,1) && SDL_SetRenderViewport(renderer,NULL));
    test_writing_decorations(layout,renderer);
    test_paper_typography(layout,renderer);
    assert(TTF_GetFontStyle(font)==TTF_STYLE_NORMAL && TTF_GetFontSize(font)==20);
    ce_rich_layout_destroy(layout); TTF_CloseFont(font); if(emoji) TTF_CloseFont(emoji);
    SDL_DestroyRenderer(renderer); SDL_DestroyWindow(window); TTF_Quit(); SDL_Quit();
    puts("rich layout tests passed");
    return 0;
}
