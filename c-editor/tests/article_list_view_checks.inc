static SDL_Surface *article_label_pixels(App *a,const char *str,bool keep_ending) {
    SDL_Rect region={0,0,118,28};
    SDL_FRect box={0,0,(float)region.w,(float)region.h};
    fill(a,box,paper(a));
    article_list_label(a,a->ui_font,str,box,ink(a),keep_ending);
    SDL_Surface *image=SDL_RenderReadPixels(a->renderer,&region);
    assert(image && image->w==region.w && image->h==region.h);
    return image;
}
static void article_list_view_checks(App *a) {
    const char *names[]={"冬季海岸行走笔记与灯塔观察记录 · 清晨航线.md",
                         "冬季海岸行走笔记与灯塔观察记录 · 傍晚航线.md",
                         "在旧港等风.txt","灯塔守夜人.json","离岸诸岛.json","雾天的声音.json"};
    const char *bodies[]={"黎明前离开港口，远处的灯塔还亮着。","落日时分，船上的人已经看见了归港的灯光。",
                          "海风从防波堤吹来。","<p>值班表最后一栏留给夜班。</p>","",""};
    char *original=copy_string(a->active); assert(original);
    for(size_t i=0;i<SDL_arraysize(names);i++) {
        assert(note_store_upsert(&a->store,names[i],bodies[i],strlen(bodies[i]))==NOTE_OK);
        CeArticleInfo info={0};
        SDL_strlcpy(info.tags,"海岸视觉回归",sizeof info.tags);
        if(i<2) {
            info.pinned=true; info.status=i?0:1;
            SDL_strlcpy(info.folder,"海岸手记",sizeof info.folder);
        }
        assert(ce_writing_article_set(&a->writing_store,names[i],&info));
    }
    SDL_strlcpy(a->tag_filter,"海岸视觉回归",sizeof a->tag_filter);
    assert(refresh_files(a) && a->visible_count==SDL_arraysize(names));
    const char *first=a->files.names[a->visible_files[0].file];
    open_note(a,first);
    assert(a->active && !strcmp(a->active,first));
    a->dark=false;
    assert(SDL_SetWindowSize(a->window,320,460)); layout(a);
    focus_key(a,SDLK_L,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    assert(article_list_candidate(a,0));
    focus_key(a,SDLK_DOWN,0);
    assert(article_list_candidate(a,1) && a->sidebar_scroll==0);
    for(size_t i=0;i<SDL_arraysize(names);i++) article_excerpt_tick(a);
    assert(*article_excerpt(a,0) && *article_excerpt(a,1) && strcmp(article_excerpt(a,0),article_excerpt(a,1)));
    uint64_t revision=ce_document_revision(a->doc);
    screenshot(a,a->notes_root,"articles-coast-320");
    assert(ce_document_revision(a->doc)==revision);
    int top=(int)a->sidebar_area.y+SIDEBAR_LIST_TOP;
    draw_sidebar(a,paper(a),ink(a));
    SDL_Surface *pixels=SDL_RenderReadPixels(a->renderer,NULL); assert(pixels);
    Uint8 r,g,b;
    assert(SDL_ReadSurfacePixel(pixels,7,top+20,&r,&g,&b,NULL) && r==66 && g==113 && b==87);
    assert(SDL_ReadSurfacePixel(pixels,5,top+ARTICLE_ROW_HEIGHT+20,&r,&g,&b,NULL) && r==119 && g==150 && b==129);
    assert(SDL_ReadSurfacePixel(pixels,(int)a->sidebar_area.w-3,top+5,&r,&g,&b,NULL) && r==119 && g==150 && b==129);
    SDL_DestroySurface(pixels);
    /* The same prefix paints identically as prose. Filename truncation also
     * paints the distinguishing final glyph even at a narrow resize width. */
    for(int middle=0;middle<=1;middle++) {
        SDL_Surface *one=article_label_pixels(a,"冬季海岸行走笔记与灯塔观察记录一",middle!=0);
        SDL_Surface *two=article_label_pixels(a,"冬季海岸行走笔记与灯塔观察记录二",middle!=0);
        assert(one->pitch==two->pitch && one->h==two->h);
        assert((memcmp(one->pixels,two->pixels,(size_t)one->pitch*one->h)!=0)==(middle!=0));
        SDL_DestroySurface(one); SDL_DestroySurface(two);
    }
    a->dark=true;
    assert(SDL_SetWindowSize(a->window,1100,760)); layout(a);
    for(size_t i=0;i<SDL_arraysize(names);i++) article_excerpt_tick(a);
    screenshot(a,a->notes_root,"articles-coast-dark");
    focus_key(a,SDLK_ESCAPE,0);
    a->dark=false; *a->tag_filter=0;
    assert(manager_filter_files(a)); open_note(a,original);
    assert(a->active && !strcmp(a->active,original));
    for(size_t i=0;i<SDL_arraysize(names);i++) assert(note_store_delete(&a->store,names[i])==NOTE_OK);
    assert(refresh_files(a));
    free(original);
}
