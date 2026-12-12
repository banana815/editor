static void book_test_finger(App *a,SDL_EventType type,float x,float y) {
    SDL_Event event; SDL_zero(event);
    int width,height; float wx,wy;
    assert(SDL_GetWindowSize(a->window,&width,&height));
    assert(SDL_RenderCoordinatesToWindow(a->renderer,x,y,&wx,&wy));
    event.type=type; event.tfinger.touchID=14; event.tfinger.fingerID=4;
    event.tfinger.windowID=SDL_GetWindowID(a->window);
    event.tfinger.x=wx/width; event.tfinger.y=wy/height;
    assert(SDL_AppEvent(a,&event)==SDL_APP_CONTINUE);
}
static const char *book_test_chapter(const BookPicker *b,size_t i) {
    assert(i<b->count); return b->files[b->order[i]].name;
}
static void book_picker_checks(App *a) {
    const char *data="Chapter text",*tag="book-picker-test";
    char filenames[12][32];
    for(size_t i=0;i<SDL_arraysize(filenames);i++) {
        SDL_snprintf(filenames[i],sizeof filenames[i],"book-picker-%02zu.txt",i);
        NoteResult created=note_store_create(&a->store,filenames[i],data,strlen(data));
        assert(created==NOTE_OK || (created==NOTE_EXISTS && note_store_save(&a->store,filenames[i],data,strlen(data))==NOTE_OK));
        CeArticleInfo info={0}; SDL_strlcpy(info.tags,tag,sizeof info.tags);
        info.pinned=i==3;
        assert(ce_writing_article_set(&a->writing_store,filenames[i],&info));
    }
    SDL_strlcpy(a->sidebar_filter.include_tags,tag,sizeof a->sidebar_filter.include_tags);
    assert(refresh_files(a) && a->visible_count==SDL_arraysize(filenames));
    assert(!a->active && tool_state(a,ACT_EXPORT_BOOK)==TOOL_OFF);
    action(a,ACT_EXPORT_BOOK); assert(a->book.open && book_enabled(a,BOOK_SCOPE));
    press(a,SDLK_ESCAPE,0); assert(!a->book.open && !a->edit->has_focus);
    *a->sidebar_filter.include_tags=0;
    SDL_strlcpy(a->tag_filter,tag,sizeof a->tag_filter);
    assert(refresh_files(a) && a->visible_count==SDL_arraysize(filenames));
    assert(load_saved_note(a,filenames[6]));
    EditBox_SetFocus(a->edit,true);
    a->edit->cursor=a->edit->highlight2=7; a->edit->highlight1=2;
    assert(SDL_SetWindowSize(a->window,320,220)); layout(a);
    int cursor=a->edit->cursor,h1=a->edit->highlight1,h2=a->edit->highlight2;
    uint64_t revision=ce_document_revision(a->doc);
    SDL_FRect editor=a->editor_area;
    action(a,ACT_TOOLS); tools_run_action(a,ACT_EXPORT_BOOK);
    BookPicker *b=&a->book;
    assert(b->open && !b->arrange && !a->edit->has_focus && b->count==0);
    assert(!book_enabled(a,BOOK_NEXT) && !strcmp(b->files[book_file(b,0)].name,filenames[3]));
    assert(SDL_RectsEqualFloat(&editor,&a->editor_area));
    SDL_FRect list=b->list,scope=b->buttons[BOOK_SCOPE],next=b->buttons[BOOK_NEXT];
    assert(list.h>=BOOK_ROW_HEIGHT && scope.y+scope.h<=list.y && list.y+list.h<=next.y);
    press(a,SDLK_RETURN,0); assert(!b->arrange);
    float x=list.x+15,y=list.y+list.h-3;
    book_test_finger(a,SDL_EVENT_FINGER_DOWN,x,y);
    book_test_finger(a,SDL_EVENT_FINGER_MOTION,x,list.y+3);
    book_test_finger(a,SDL_EVENT_FINGER_UP,x,list.y+3);
    assert(b->scroll>0 && !b->count);
    book_test_finger(a,SDL_EVENT_FINGER_DOWN,x,y);
    book_test_finger(a,SDL_EVENT_FINGER_CANCELED,x,y);
    assert(!b->pressed && !b->count);
    press(a,SDLK_HOME,0); assert(b->scroll==0);
    press(a,SDLK_SPACE,0); press(a,SDLK_DOWN,0); press(a,SDLK_SPACE,0);
    assert(b->count==2 && !strcmp(book_test_chapter(b,0),filenames[3]));
    press(a,SDLK_TAB,0); assert(b->focus==BOOK_SCOPE);
    press(a,SDLK_RETURN,0); assert(b->all_files && book_rows(b)==a->files.count && b->count==2);
    tap(a,scope); assert(!b->all_files && book_rows(b)==12);
    tap(a,b->buttons[BOOK_ALL]); tap(a,b->buttons[BOOK_ALL]);
    assert(b->count==12 && !strcmp(book_test_chapter(b,1),filenames[0]));
    tap(a,next); assert(b->arrange && b->focus==BOOK_LIST);
    press(a,SDLK_DOWN,SDL_KMOD_ALT); assert(b->row==1 && !strcmp(book_test_chapter(b,0),filenames[0]));
    tap(a,b->buttons[BOOK_UP]); assert(!b->row && !strcmp(book_test_chapter(b,0),filenames[3]));
    press(a,SDLK_DELETE,0); assert(b->count==11 && !strcmp(book_test_chapter(b,0),filenames[0]));
    press(a,SDLK_ESCAPE,0); assert(b->open && !b->arrange && b->count==11);
    press(a,SDLK_SPACE,0); assert(b->count==12 && !strcmp(book_test_chapter(b,11),filenames[3]));
    assert(SDL_SetWindowSize(a->window,390,760)); layout(a);
    screenshot(a,a->notes_root,"writing-book-selection");
    press(a,SDLK_RETURN,0); press(a,SDLK_END,0);
    assert(b->arrange && b->row==11 && b->scroll>0);
    assert(SDL_SetWindowSize(a->window,1100,760)); layout(a);
    screenshot(a,a->notes_root,"writing-book-chapters");
    press(a,SDLK_RETURN,0); assert(a->prompt_mode==PROMPT_BOOK_TITLE);
    type_text(a,"合订测试"); assert(!strcmp(a->prompt->text->text,"合订测试"));
    press(a,SDLK_RETURN,0); assert(a->book_export && a->prompt_mode==PROMPT_NONE && !a->edit->has_focus);
    press(a,SDLK_ESCAPE,0); assert(!a->book_export && b->arrange && b->count==12);

    /* A removed article may disappear from the live sidebar while the modal
     * is open. It must cause a named failure and leave the book editable. */
    assert(note_store_delete(&a->store,filenames[0])==NOTE_OK && refresh_files(a));
    press(a,SDLK_RETURN,0);
    assert(a->prompt_mode==PROMPT_BOOK_TITLE && !strcmp(a->prompt->text->text,"合订测试"));
    press(a,SDLK_RETURN,0); assert(a->book_export);
    assert(SDL_AppIterate(a)==SDL_APP_CONTINUE);
    assert(!a->book_export && b->open && b->arrange && a->prompt_mode==PROMPT_BOOK_TITLE);
    assert(strstr(a->prompt_error,filenames[0]) && !strcmp(a->prompt->text->text,"合订测试"));
    press(a,SDLK_ESCAPE,0); assert(!a->edit->has_focus && b->count==12);
    press(a,SDLK_HOME,0); tap(a,b->buttons[BOOK_REMOVE]);
    assert(b->count==11 && !strcmp(book_test_chapter(b,0),filenames[1]));
    book_test_dialog=true;
    const PlatformExportStatus outcomes[]={PLATFORM_EXPORT_CANCELED,PLATFORM_EXPORT_FAILED,PLATFORM_EXPORT_DONE};
    for(size_t n=0;n<SDL_arraysize(outcomes);n++) {
        if(a->prompt_mode==PROMPT_NONE) press(a,SDLK_RETURN,0);
        assert(a->prompt_mode==PROMPT_BOOK_TITLE && !strcmp(a->prompt->text->text,"合订测试"));
        press(a,SDLK_RETURN,0);
        assert(a->book_export && !b->awaiting_save);
        for(size_t frame=0;frame<=b->count;frame++) assert(SDL_AppIterate(a)==SDL_APP_CONTINUE);
        assert(b->awaiting_save && a->export_job && !a->book_export && a->export_job==book_test_job);
        press(a,SDLK_ESCAPE,0); press(a,SDLK_TAB,0); tap(a,b->buttons[BOOK_NEXT]); tap(a,b->buttons[BOOK_CLOSE]);
        assert(b->open && b->awaiting_save && !a->edit->has_focus && a->prompt_mode==PROMPT_NONE);
        book_test_status=outcomes[n]; assert(SDL_AppIterate(a)==SDL_APP_CONTINUE);
        assert(!b->awaiting_save && !a->export_job && !book_test_job);
        if(outcomes[n]==PLATFORM_EXPORT_DONE) break;
        assert(b->open && b->arrange && b->count==11 && !strcmp(b->title,"合订测试"));
        assert(!strcmp(book_test_chapter(b,0),filenames[1]) && !strcmp(book_test_chapter(b,10),filenames[3]));
        if(outcomes[n]==PLATFORM_EXPORT_CANCELED) assert(a->prompt_mode==PROMPT_NONE && b->focus==BOOK_LIST);
        else assert(a->prompt_mode==PROMPT_BOOK_TITLE && strstr(a->prompt_error,"Fixture write failure"));
    }
    book_test_dialog=false;
    assert(!b->open && a->edit->has_focus && ce_document_revision(a->doc)==revision);
    assert(a->edit->cursor==cursor && a->edit->highlight1==h1 && a->edit->highlight2==h2);
    CeArticleInfo info={0};
    assert(ce_writing_article_get(&a->writing_store,filenames[11],&info));
    info.material=true; assert(ce_writing_article_set(&a->writing_store,filenames[11],&info));
    assert(refresh_files(a)); action(a,ACT_EXPORT_BOOK);
    assert(b->open && b->visible_count==11);
    tap(a,b->buttons[BOOK_ALL]); assert(b->count==10);
    for(size_t i=0;i<b->count;i++) assert(strcmp(book_test_chapter(b,i),filenames[11]));
    press(a,SDLK_END,0); press(a,SDLK_SPACE,0);
    assert(b->count==11 && !strcmp(book_test_chapter(b,10),filenames[11]));
    tap(a,b->buttons[BOOK_ALL]); assert(b->count==11); /* Keep explicit material choices. */
    press(a,SDLK_ESCAPE,0);
    a->material_filter=2; assert(refresh_files(a)); action(a,ACT_EXPORT_BOOK);
    assert(b->open && b->visible_count==1 && !book_enabled(a,BOOK_ALL));
    press(a,SDLK_SPACE,0); assert(b->count==1 && !strcmp(book_test_chapter(b,0),filenames[11]));
    press(a,SDLK_ESCAPE,0); a->material_filter=0;
    free(a->active); a->active=NULL;
    for(size_t i=1;i<SDL_arraysize(filenames);i++) assert(note_store_delete(&a->store,filenames[i])==NOTE_OK);
    a->tag_filter[0]=0; assert(refresh_files(a));
}
