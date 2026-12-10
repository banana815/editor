/* Compare edits through the normal controller-facing entry point against a
 * second layout which has never seen the previous revision. */
static SDL_Surface *prefix_pixels(CeRichLayout *layout,size_t length) {
    SDL_Renderer *renderer=layout->renderer;
    SDL_Rect page={0,0,(int)ceilf(layout->width)+2,(int)ceilf(layout->height)+2};
    assert(SDL_SetRenderClipRect(renderer,NULL) && SDL_SetRenderDrawColor(renderer,255,255,255,255));
    assert(SDL_RenderClear(renderer) && ce_rich_layout_draw(layout,0,0,NULL,1,length-1));
    SDL_Surface *pixels=SDL_RenderReadPixels(renderer,&page);
    assert(pixels && pixels->w==page.w && pixels->h==page.h);
    return pixels;
}
static void compare_pixels(SDL_Surface *expected,SDL_Surface *got) {
    assert(expected->format==got->format && expected->w==got->w && expected->h==got->h);
    size_t bytes=(size_t)expected->w*SDL_BYTESPERPIXEL(expected->format);
    for(int y=0;y<expected->h;y++)
        assert(!memcmp((Uint8 *)expected->pixels+y*expected->pitch,(Uint8 *)got->pixels+y*got->pitch,bytes));
    SDL_DestroySurface(got); SDL_DestroySurface(expected);
}
static void compare_prefix_layout(CeRichLayout *actual,CeRichLayout *fresh,size_t length) {
    assert(ce_rich_layout_height(actual)==ce_rich_layout_height(fresh));
    SDL_FRect outside;
    assert(!ce_rich_layout_caret(actual,length+1,&outside));
    for(size_t i=0;i<=length;i++) {
        for(int side=0;side<=1;side++) {
            SDL_FRect expected,got;
            assert(ce_rich_layout_caret_affinity(fresh,i,side!=0,&expected));
            assert(ce_rich_layout_caret_affinity(actual,i,side!=0,&got));
            assert(SDL_RectsEqualFloat(&expected,&got));
            int direction=side?1:-1;
            assert(ce_rich_layout_step(actual,i,direction)==ce_rich_layout_step(fresh,i,direction));
        }
    }
    for(float y=-1;y<=fresh->height+1;y+=9) for(float x=-1;x<=fresh->width+1;x+=13)
        assert(ce_rich_layout_hit_test(actual,x,y)==ce_rich_layout_hit_test(fresh,x,y));
    compare_pixels(prefix_pixels(fresh,length),prefix_pixels(actual,length));
}
static void check_prefix_edit(CeRichLayout *layout,CeDocument *doc,float width,const CeRichTheme *theme,
                              CeRichCitationSource *source) {
    update_checked(layout,doc,width,theme,source);
    CeRichLayout *fresh=ce_rich_layout_create(layout->renderer,layout->base); assert(fresh);
    ce_rich_layout_set_fallback(fresh,layout->fallback);
    update_checked(fresh,doc,width,theme,source);
    compare_prefix_layout(layout,fresh,ce_document_length(doc));
    ce_rich_layout_destroy(fresh);
}
static void test_prefix_edits(CeRichLayout *layout,const CeRichTheme *theme) {
    CeDocument *doc=ce_document_new(); assert(doc);
    const char *body="<h2>海港</h2><p><em>Tide</em> é 中文🙂</p><ol start=\"7\"><li><p>航道</p></li></ol>"
        "<blockquote><p>first line<br>second line</p></blockquote><p>尾声</p>";
    assert(ce_document_import(doc,body,CE_FORMAT_HTML,message,sizeof message));
    Source state={.status=CE_RICH_CITATION_ABSENT};
    CeRichCitationSource source={0,&state,resolve};
    const float width=160;
    check_prefix_edit(layout,doc,width,theme,&source);
    Fragment *italic=find_fragment(layout,"Tide",0); assert(italic && italic->italic);
    TTF_Text *prefix_text=italic->text;
    assert(ce_document_insert(doc,ce_document_length(doc),"。再过一阵，船就靠岸了。"));
    source.revision++; /* The editor advances the citation revision on text edits. */
    check_prefix_edit(layout,doc,width,theme,&source);
    italic=find_fragment(layout,"Tide",0);
    assert(italic && italic->text==prefix_text && italic->italic);

    /* The old final block now needs a separator. Truncating the same suffix
     * removes it again. Both boundaries must match a freshly shaped draft. */
    assert(ce_document_insert(doc,ce_document_length(doc),"\n"));
    check_prefix_edit(layout,doc,width,theme,&source);
    assert(ce_document_undo(doc));
    check_prefix_edit(layout,doc,width,theme,&source);
    CeBlockInfo list; assert(ce_document_block_info(doc,2,&list) && list.kind==CE_BLOCK_ORDERED);
    assert(ce_document_set_writing_block(doc,list.start,CE_BLOCK_ORDERED,NULL,123));
    check_prefix_edit(layout,doc,width,theme,&source); /* Only the outer list start changed. */
    CeBlockInfo second; assert(ce_document_block_info(doc,1,&second));
    assert(ce_document_style(doc,second.start,second.start+4,CE_MARK_COLOR,"#d83212",true));
    check_prefix_edit(layout,doc,width,theme,&source); /* Same UTF-8, different ink. */
    assert(ce_document_insert(doc,0,"新"));
    check_prefix_edit(layout,doc,width,theme,&source);
    CeRichTheme dark=ce_rich_theme_default(true); dark.line_spacing=1;
    check_prefix_edit(layout,doc,110,&dark,&source);
    TTF_Font *emoji=layout->fallback;
    ce_rich_layout_set_fallback(layout,NULL);
    check_prefix_edit(layout,doc,110,&dark,&source);
    ce_rich_layout_set_fallback(layout,emoji);
    check_prefix_edit(layout,doc,110,&dark,&source);
    ce_document_free(doc);
}
static void test_prefix_failure(CeRichLayout *layout,const CeRichTheme *theme) {
    Source state={.status=CE_RICH_CITATION_VALID,.citation=citation("Source",0)};
    CeRichCitationSource source={0,&state,resolve};
    const char *original="<p><em>Harbor</em></p><p>old</p>";
    const char *edited="<p><em>Harbor</em></p><p><strong>changed tail</strong></p>"
        "<div data-type=\"zoteroCitationBlock\" citationid=\"c1\"></div>";
    CeDocument *before=ce_document_new(),*after=ce_document_new(); assert(before && after);
    assert(ce_document_import(before,original,CE_FORMAT_HTML,message,sizeof message));
    assert(ce_document_import(after,edited,CE_FORMAT_HTML,message,sizeof message));
    CeRichLayout *reference=ce_rich_layout_create(layout->renderer,layout->base); assert(reference);
    ce_rich_layout_set_fallback(reference,layout->fallback);
    update_checked(reference,before,195,theme,&source);
    update_checked(layout,before,195,theme,&source);
    size_t generation=ce_rich_layout_generation(layout);
    Fragment *prefix=find_fragment(layout,"Harbor",0); assert(prefix);
    TTF_Text *kept=prefix->text;
    state.status=CE_RICH_CITATION_ERROR;
    assert(!ce_rich_layout_update_citations(layout,after,195,theme,&source));
    assert(strstr(ce_rich_layout_error(layout),"Deliberate") && ce_rich_layout_generation(layout)==generation);
    compare_prefix_layout(layout,reference,ce_document_length(before));
    state.status=CE_RICH_CITATION_VALID;
    check_prefix_edit(layout,after,195,theme,&source);
    prefix=find_fragment(layout,"Harbor",0);
    assert(prefix && prefix->text==kept);
    /* A resolver can change the visible citation even with identical JSON. */
    ce_citation_cache_free(state.citation);
    state.citation=citation("Revised source",CE_CSL_BOLD); source.revision++;
    check_prefix_edit(layout,after,195,theme,&source);
    assert(find_fragment(layout,"Revised",0) && !find_fragment(layout,"Source",0));
    /* Adding a later passage may change document-dependent citation output.
     * An unchanged atom and external source revision cannot establish reuse. */
    assert(ce_document_insert(after,ce_document_length(after),"after the citation"));
    ce_citation_cache_free(state.citation);
    state.citation=citation("Updated source",0);
    check_prefix_edit(layout,after,195,theme,&source);
    assert(find_fragment(layout,"Updated",0) && !find_fragment(layout,"Revised",0));
    ce_rich_layout_destroy(reference); ce_document_free(before); ce_document_free(after);
    ce_citation_cache_free(state.citation);
}

static void test_suffix_edits(CeRichLayout *layout,const CeRichTheme *theme) {
    const char *html="<p>Harbor</p><p>low</p><p><em>Tide</em> after the edit</p><p>终点</p>";
    CeDocument *before=ce_document_new(); assert(before);
    assert(ce_document_import(before,html,CE_FORMAT_HTML,message,sizeof message));
    CeDocument *after=ce_document_copy(before); assert(after);
    CeBlockInfo middle,tail;
    assert(ce_document_block_info(before,1,&middle) && ce_document_block_info(before,2,&tail));
    size_t tail_start=tail.start;
    assert(ce_document_insert(after,middle.end," winds"));
    const float width=185;
    CeRichLayout *reference=ce_rich_layout_create(layout->renderer,layout->base); assert(reference);
    ce_rich_layout_set_fallback(reference,layout->fallback);
    update_checked(reference,before,width,theme,NULL);
    update_checked(layout,before,width,theme,NULL);
    size_t failures=0;
    SDL_FRect original;
    assert(ce_rich_layout_caret(layout,tail.start,&original));
    TTF_Text *kept=find_fragment(layout,"Tide",0)->text;
    check_prefix_edit(layout,after,width,theme,NULL);
    assert(find_fragment(layout,"Tide",0)->text==kept);
    SDL_FRect rebased;
    assert(ce_document_block_info(after,2,&tail) && tail.start==tail_start+strlen(" winds"));
    assert(ce_rich_layout_caret(layout,tail.start,&rebased) && SDL_RectsEqualFloat(&original,&rebased));
    const char *wrapped="a much longer line to wrap through the writing column ";
    assert(ce_document_insert(after,middle.start,wrapped));
    update_checked(layout,before,width,theme,NULL);
    /* On each retry draw the old page. Both retained ends may already have
     * been staged when allocating row/cluster/fragment storage fails. */
    for(size_t point=1;;point++) {
        Fragment *end=find_fragment(layout,"Tide",0); assert(end && end->italic);
        TTF_Text *text=end->text;
        size_t generation=ce_rich_layout_generation(layout);
        allocation_count=0; allocation_failure=point;
        bool ok=ce_rich_layout_update_citations(layout,after,width,theme,NULL);
        size_t calls=allocation_count;
        allocation_failure=0;
        if(ok) {
            if(calls<point) {
                end=find_fragment(layout,"Tide",0);
                assert(end && end->text==text && end->italic);
                break;
            }
            /* An optional allocation may recover by doing a full reflow. */
            check_prefix_edit(layout,after,width,theme,NULL);
            update_checked(layout,before,width,theme,NULL);
        } else {
            assert(calls>=point && ce_rich_layout_generation(layout)==generation);
            compare_prefix_layout(layout,reference,ce_document_length(before));
            failures++;
        }
    }
    assert(failures);
    check_prefix_edit(layout,after,width,theme,NULL);
    assert(ce_document_block_info(after,2,&tail) && tail.start==tail_start+strlen(" winds")+strlen(wrapped));
    assert(ce_rich_layout_caret(layout,tail.start,&rebased) && rebased.y>original.y);
    kept=find_fragment(layout,"Tide",0)->text;
    assert(ce_document_undo(after));
    check_prefix_edit(layout,after,width,theme,NULL);
    assert(find_fragment(layout,"Tide",0)->text==kept);
    assert(ce_document_insert(after,middle.start,"New paragraph\n"));
    check_prefix_edit(layout,after,width,theme,NULL);
    assert(find_fragment(layout,"Tide",0)->text==kept && !ce_document_can_redo(after));
    printf("incremental reflow: %zu allocation failures retained geometry and pixels\n",failures);
    ce_rich_layout_destroy(reference); ce_document_free(before); ce_document_free(after);
}

static void test_suffix_boundaries(CeRichLayout *layout,const CeRichTheme *theme) {
    CeDocument *doc=ce_document_new(); assert(doc);
    assert(ce_document_import(doc,"A\nB",CE_FORMAT_TEXT,message,sizeof message));
    /* The last block can become the only block, gain a preceding separator,
     * or disappear. Compare both caret affinities on each side of the cut. */
    const struct { size_t from,to; const char *replacement,*expected; } changes[]={
        {0,1,"AX","AX\nB"}, {0,2,"","\nB"}, {0,1,"","B"},
        {0,0,"A\n","A\nB"}, {1,3,"","A"}, {1,1,"\n","A\n"}
    };
    check_prefix_edit(layout,doc,130,theme,NULL);
    for(size_t i=0;i<SDL_arraysize(changes);i++) {
        assert(ce_document_replace(doc,changes[i].from,changes[i].to,changes[i].replacement));
        assert(!strcmp(ce_document_text(doc),changes[i].expected));
        check_prefix_edit(layout,doc,130,theme,NULL);
    }
    ce_document_free(doc);
}

static void test_edit_between_citations(CeRichLayout *layout,const CeRichTheme *theme) {
    const char *html="<p>Lead</p><div data-type='zoteroCitationBlock' citationid='c1'></div>"
        "<p><em>Between</em> 岸边 👩‍💻</p><div data-type='zoteroEndnoteSection' entriesjson='[]'></div><p>Tail</p>";
    CeDocument *doc=ce_document_new(); assert(doc && ce_document_import(doc,html,CE_FORMAT_HTML,message,sizeof message));
    Source state={.citation=citation("Original",0),.bibliography=bibliography("flush",false,1,0,columns),
                  .status=CE_RICH_CITATION_VALID};
    CeRichCitationSource source={1,&state,resolve};
    CeRichLayout *previous=ce_rich_layout_create(layout->renderer,layout->base); assert(previous);
    ce_rich_layout_set_fallback(previous,layout->fallback);
    update_checked(previous,doc,280,theme,&source); update_checked(layout,doc,280,theme,&source);
    size_t length=ce_document_length(doc),generation=ce_rich_layout_generation(layout);
    Fragment *middle=find_fragment(layout,"Between",0),*end=find_fragment(layout,"Tail",0);
    assert(middle && end); TTF_Text *middle_text=middle->text,*end_text=end->text;
    /* The first citation changes while the second resolver fails. Old text,
     * selection and pixels between those atoms must survive in the old note. */
    assert(ce_document_insert(doc,0,"New paragraph\n"));
    ce_citation_cache_free(state.citation); state.citation=citation("שלום",0);
    state.calls=0; state.fail_bibliography=true;
    assert(!ce_rich_layout_update_citations(layout,doc,280,theme,&source));
    assert(state.calls==2 && ce_rich_layout_generation(layout)==generation && find_fragment(layout,"Original",0));
    compare_prefix_layout(layout,previous,length);
    state.calls=0; state.fail_bibliography=false;
    update_checked(layout,doc,280,theme,&source);
    assert(state.calls==2 && !find_fragment(layout,"Original",0) && find_fragment(layout,"此引用的格式暂不支持",0));
    middle=find_fragment(layout,"Between",0); end=find_fragment(layout,"Tail",0);
    assert(middle && middle->text==middle_text && end && end->text==end_text);
    check_prefix_edit(layout,doc,280,theme,&source);
    ce_citation_cache_free(state.citation); ce_citation_cache_free(state.bibliography);
    ce_rich_layout_destroy(previous); ce_document_free(doc);
}

static void test_wrapped_paragraph_edits(CeRichLayout *layout,const CeRichTheme *theme) {
    const char *passage="WAVE office affinity fj é 👩🏽‍💻 “岸边，风很轻。” ";
    char html[4096]="<p><em>AV</em> <strong>Shore</strong> ";
    for(int i=0;i<25;i++) strcat(html,passage);
    strcat(html,"<br><br><u>Returning at low tide.</u></p>"
                "<div data-type='zoteroCitationBlock' citationid='c1'></div>");
    Source state={.citation=citation("Source",0),.status=CE_RICH_CITATION_VALID};
    CeRichCitationSource source={1,&state,resolve};
    CeDocument *doc=ce_document_new();
    assert(doc && ce_document_import(doc,html,CE_FORMAT_HTML,message,sizeof message));
    const float width=580;
    update_checked(layout,doc,width,theme,&source);
    CeBlockInfo para;
    assert(ce_document_block_info(doc,0,&para) && layout->row_count>8);
    size_t old_length=ce_document_length(doc),generation=ce_rich_layout_generation(layout);
    CeRichLayout *old=ce_rich_layout_create(layout->renderer,layout->base); assert(old);
    ce_rich_layout_set_fallback(old,layout->fallback);
    update_checked(old,doc,width,theme,&source);
    TTF_Text *italic=find_fragment(layout,"AV",0)->text,*bold=find_fragment(layout,"Shore",0)->text;
    assert(ce_document_insert(doc,para.end," ⚓"));
    /* The later resolver can fail after the updated paragraph has already
     * staged its unchanged rows. Both their text and selection must survive. */
    state.status=CE_RICH_CITATION_ERROR;
    assert(!ce_rich_layout_update_citations(layout,doc,width,theme,&source));
    assert(ce_rich_layout_generation(layout)==generation);
    compare_prefix_layout(layout,old,old_length);
    ce_rich_layout_destroy(old);
    state.status=CE_RICH_CITATION_VALID;
    check_prefix_edit(layout,doc,width,theme,&source);
    assert(find_fragment(layout,"AV",0)->text==italic && find_fragment(layout,"Shore",0)->text==bold);
    assert(ce_document_undo(doc));
    check_prefix_edit(layout,doc,width,theme,&source);
    /* Continue typing at an actual soft line break after undo. Rejoining a
     * word there may change kerning, ligatures and where the next line ends. */
    size_t boundary=layout->rows[layout->row_count/2].start;
    assert(ce_document_insert(doc,boundary,"fi"));
    check_prefix_edit(layout,doc,width,theme,&source);
    assert(!ce_document_can_redo(doc));
    ce_citation_cache_free(state.citation); ce_document_free(doc);
}

static SDL_Surface *shifted_page(CeRichLayout *layout,float top,size_t start,size_t end) {
    SDL_Renderer *renderer=layout->renderer;
    SDL_FRect view={0,0,210,140};
    assert(SDL_SetRenderDrawColor(renderer,255,255,255,255) && SDL_RenderClear(renderer));
    assert(ce_rich_layout_draw(layout,0,-top,&view,start,end));
    SDL_Surface *pixels=SDL_RenderReadPixels(renderer,NULL); assert(pixels); return pixels;
}
static void test_long_fallback_measurement(SDL_Renderer *renderer,TTF_Font *font,TTF_Font *emoji,const CeRichTheme *theme) {
    /* Han glyphs come from the fallback here. The first screen of a long
     * unbroken segment must wrap exactly as a short excerpt of that text. */
    const char line[]="窗外雨声渐渐停了。春天的第一阵风，吹过桥边的书摊。";
    size_t unit=sizeof(line)-1,repeats=600;
    char *body=malloc(unit*repeats+1); assert(body);
    for(size_t i=0;i<repeats;i++) memcpy(body+unit*i,line,unit);
    body[unit*repeats]=0;
    CeDocument *doc=ce_document_new(); assert(doc);
    CeRichLayout *full=ce_rich_layout_create(renderer,emoji),*excerpt=ce_rich_layout_create(renderer,emoji);
    assert(full && excerpt);
    ce_rich_layout_set_fallback(full,font); ce_rich_layout_set_fallback(excerpt,font);
    assert(ce_document_import(doc,body,CE_FORMAT_TEXT,message,sizeof message));
    update_checked(full,doc,210,theme,NULL);
    body[unit*8]=0;
    assert(ce_document_import(doc,body,CE_FORMAT_TEXT,message,sizeof message));
    update_checked(excerpt,doc,210,theme,NULL);
    compare_pixels(shifted_page(excerpt,0,6,unit*2),shifted_page(full,0,6,unit*2));
    for(size_t at=0;at<unit*3;at+=3) {
        SDL_FRect expected,actual;
        assert(ce_rich_layout_caret(excerpt,at,&expected) && ce_rich_layout_caret(full,at,&actual));
        assert(SDL_RectsEqualFloat(&expected,&actual));
    }
    ce_rich_layout_destroy(excerpt); ce_rich_layout_destroy(full); ce_document_free(doc); free(body);
}
static void test_long_paragraph_viewport(CeRichLayout *layout,const CeRichTheme *theme) {
    char html[12000]="<p>";
    for(int i=0;i<48;i++)
        strcat(html,"<strong>Shore</strong> <em>晨光</em> <u>é</u> <mark>low tide</mark> 🙂<br><br>");
    strcat(html,"End</p>");
    CeDocument *doc=ce_document_new();
    assert(doc && ce_document_import(doc,html,CE_FORMAT_HTML,message,sizeof message));
    update_checked(layout,doc,180,theme,NULL);
    assert(layout->block_count==1 && layout->fragment_count>200 && layout->row_count>90);
    SDL_FRect view={0,0,180,42.75f};
    for(size_t row=0;row<layout->row_count;row++) {
        float y=.25f-layout->rows[row].rect.y;
        size_t first,end;
        visible_fragments(layout,y,&view,&first,&end);
        assert(end-first<layout->fragment_count/4);
        for(size_t i=0;i<layout->fragment_count;i++) {
            SDL_FRect rect=layout->fragments[i].rect; rect.y+=y;
            if(rect.y+rect.h>=view.y && rect.y<=view.y+view.h) assert(i>=first && i<end);
        }
    }
    ce_document_free(doc);
}
static SDL_Surface *tall_image(void *context,const cJSON *image,char *error,size_t cap) {
    (void)context; (void)error; (void)cap;
    bool tall=strstr(jstr(jfield(image,"attrs"),"src"),"tall")!=NULL;
    SDL_Surface *surface=SDL_CreateSurface(tall?3:23,tall?3000:17,SDL_PIXELFORMAT_RGBA32);
    assert(surface && SDL_FillSurfaceRect(surface,NULL,SDL_MapSurfaceRGB(surface,30,115,140)));
    return surface;
}
static void test_shifted_image(SDL_Renderer *renderer,TTF_Font *font,TTF_Font *emoji) {
    /* Near 2^17 the distance between representable y coordinates doubles.
     * A uniformly translated copy can differ from a cold layout at this cut. */
    const char *body="{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"Lead\"}]},"
        "{\"type\":\"image\",\"attrs\":{\"src\":\"notelab-asset:tall.png\",\"width\":130.94,\"caption\":\"Harbor\"}},"
        "{\"type\":\"orderedList\",\"attrs\":{\"start\":8},\"content\":[{\"type\":\"listItem\",\"content\":["
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"Far shore\",\"marks\":[{\"type\":\"italic\"}]},"
        "{\"type\":\"text\",\"text\":\" 🙂\"}]},{\"type\":\"bulletList\",\"content\":[{\"type\":\"listItem\",\"content\":["
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"岸边\"}]}]}]}]}]},"
        "{\"type\":\"image\",\"attrs\":{\"src\":\"notelab-asset:shore.png\",\"width\":31.25}},"
        "{\"type\":\"blockquote\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"Late tide\","
        "\"marks\":[{\"type\":\"highlight\"}]},{\"type\":\"hardBreak\"},{\"type\":\"text\",\"text\":\"é 👩‍💻\"}]}]},"
        "{\"type\":\"horizontalRule\"},{\"type\":\"codeBlock\",\"content\":[{\"type\":\"text\",\"text\":\"End\"}]}]}";
    CeDocument *doc=ce_document_new(); assert(doc && ce_document_import(doc,body,CE_FORMAT_JSON,message,sizeof message));
    TTF_Font *base=TTF_CopyFont(font); assert(base && TTF_SetFontSize(base,17.5f));
    CeRichImageSource images={1,NULL,tall_image};
    CeRichTheme theme=ce_rich_theme_default(false); theme.line_spacing=1;
    CeRichLayout *layout=ce_rich_layout_create(renderer,base); assert(layout);
    ce_rich_layout_set_images(layout,&images); ce_rich_layout_set_fallback(layout,emoji);
    update_checked(layout,doc,210,&theme,NULL);
    SDL_FRect old;
    CeBlockInfo list;
    assert(ce_document_block_info(doc,2,&list) && ce_rich_layout_caret(layout,list.start,&old) && old.y<131072);
    assert(ce_document_insert(doc,0,"One\nTwo\nThree\nFour\nFive\n"));
    for(int down=1;down>=0;down--) {
        if(!down) assert(ce_document_undo(doc));
        CeRichLayout *fresh=ce_rich_layout_create(renderer,base); assert(fresh);
        ce_rich_layout_set_images(fresh,&images); ce_rich_layout_set_fallback(fresh,emoji);
        update_checked(layout,doc,210,&theme,NULL); update_checked(fresh,doc,210,&theme,NULL);
        assert(ce_rich_layout_height(layout)==ce_rich_layout_height(fresh));
        assert(ce_document_block_info(doc,down?7:2,&list));
        SDL_FRect anchor; assert(ce_rich_layout_caret(fresh,list.start,&anchor) && (anchor.y>131072)==(down!=0));
        size_t end=ce_document_length(doc);
        for(size_t i=0;i<=end;i++) for(int side=0;side<=1;side++) {
            SDL_FRect a,b; assert(ce_rich_layout_caret_affinity(layout,i,side!=0,&a));
            assert(ce_rich_layout_caret_affinity(fresh,i,side!=0,&b) && SDL_RectsEqualFloat(&a,&b));
            assert(ce_rich_layout_hit_test(layout,b.x,b.y+b.h*.5f)==ce_rich_layout_hit_test(fresh,b.x,b.y+b.h*.5f));
        }
        for(int density=1;density<=2;density++) {
            SDL_Texture *page=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,210*density,140*density);
            assert(page && SDL_SetRenderTarget(renderer,page));
            assert(SDL_SetRenderLogicalPresentation(renderer,210,140,SDL_LOGICAL_PRESENTATION_STRETCH));
            float positions[]={anchor.y-8,ce_rich_layout_height(fresh)-140};
            for(size_t i=0;i<SDL_arraysize(positions);i++)
                compare_pixels(shifted_page(fresh,positions[i],list.start,end-1),shifted_page(layout,positions[i],list.start,end-1));
            assert(SDL_SetRenderTarget(renderer,NULL)); SDL_DestroyTexture(page);
        }
        ce_rich_layout_destroy(fresh);
    }
    ce_rich_layout_destroy(layout); TTF_CloseFont(base); ce_document_free(doc);
}
