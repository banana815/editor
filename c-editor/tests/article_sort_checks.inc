#include "note_time_fixture.h"

static const char *sort_row_name(const App *a,size_t row) {
    assert(row<a->visible_count);
    return a->files.names[a->visible_files[row].file];
}

static void sort_expect_rows(const App *a,const char *letters) {
    assert(a->visible_count==strlen(letters));
    for(size_t row=0;letters[row];row++) {
        char name[32]; SDL_snprintf(name,sizeof name,"sort-%c.txt",letters[row]);
        assert(!strcmp(sort_row_name(a,row),name));
    }
}

static void article_sort_checks(App *a) {
    const char *names[]={"sort-A.txt","sort-B.txt","sort-C.txt","sort-D.txt","sort-E.txt","sort-X.txt"};
    const int64_t clock_ms=1700000000000;
    const int modified[]={20,40,40,10,30,50};
    assert(!a->sort_modified && a->active);
    char *original=copy_string(a->active); assert(original);
    for(size_t i=0;i<SDL_arraysize(names);i++) {
        CeArticleInfo info={.pinned=i==3 || i==4,.status=1,.material=i==5};
        SDL_strlcpy(info.folder,"试写",sizeof info.folder);
        SDL_strlcpy(info.tags,"sorting",sizeof info.tags);
        assert(note_store_upsert(&a->store,names[i],"A note",6)==NOTE_OK);
        note_time_fixture_set(a->notes_root,names[i],clock_ms+modified[i]*1000);
        assert(ce_writing_article_set(&a->writing_store,names[i],&info));
    }
    SDL_strlcpy(a->folder_filter,"试写",sizeof a->folder_filter);
    SDL_strlcpy(a->tag_filter,"sorting",sizeof a->tag_filter);
    a->status_filter=2; a->material_filter=1;
    assert(refresh_files(a)); sort_expect_rows(a,"DEABC");
    assert(SDL_SetWindowSize(a->window,320,640)); layout(a); manager_show(a,0); manager_layout(a);
    SDL_FRect saved=a->manager_buttons[MAN_SAVED_FILTERS],sort=a->manager_buttons[MAN_SORT];
    assert(saved.y==sort.y && sort.x>=saved.x+saved.w && sort.w>=44 && sort.h>=44);
    assert(ui_label_width(a,a->ui_font,"排序：最近修改")<=sort.w-16);
    finger(a,SDL_EVENT_FINGER_DOWN,160,470); finger(a,SDL_EVENT_FINGER_MOTION,160,330);
    finger(a,SDL_EVENT_FINGER_UP,160,330);
    manager_layout(a); sort=a->manager_buttons[MAN_SORT];
    assert(a->manager_scroll>0 && sort.y+sort.h<=a->manager_area.y+a->manager_area.h);
    focus_tap(a,sort); assert(a->manager_open && a->sort_modified); sort_expect_rows(a,"EDBCA");
    focus_key(a,SDLK_S,SDL_KMOD_CTRL);
    SDL_Event repeat; SDL_zero(repeat); repeat.type=SDL_EVENT_KEY_DOWN; repeat.key.key=SDLK_S; repeat.key.repeat=true;
    assert(SDL_AppEvent(a,&repeat)==SDL_APP_CONTINUE && a->sort_modified);
    focus_key(a,SDLK_S,0); assert(!a->sort_modified); sort_expect_rows(a,"DEABC");
    focus_key(a,SDLK_S,0); assert(a->sort_modified); focus_key(a,SDLK_ESCAPE,0);

    /* A real save moves A up only within its pin group. The current keyboard
     * target is B, whose row changes in the process. */
    assert(SDL_SetWindowSize(a->window,1100,760)); layout(a);
    assert(load_saved_note(a,names[0])); assert(edit_replace(a,0,0,"fresh ")); sync_view(a); mark_changed(a);
    focus_key(a,SDLK_L,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); focus_key(a,SDLK_HOME,0);
    focus_key(a,SDLK_DOWN,0); focus_key(a,SDLK_DOWN,0);
    assert(a->article_nav.keyboard && !strcmp(sort_row_name(a,a->article_nav.selected),names[1]));
    assert(save_document(a)); sort_expect_rows(a,"EDABC");
    assert(a->article_nav.keyboard && !strcmp(sort_row_name(a,a->article_nav.selected),names[1]));
    focus_key(a,SDLK_RETURN,0); assert(!a->article_nav.keyboard && !strcmp(a->active,names[1]));
    /* Also exercise Return when switching documents itself performs the save. */
    assert(load_saved_note(a,names[2])); assert(edit_replace(a,0,0,"new ")); sync_view(a); mark_changed(a);
    focus_key(a,SDLK_L,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); focus_key(a,SDLK_UP,0);
    assert(a->article_nav.keyboard && !strcmp(sort_row_name(a,a->article_nav.selected),names[1]));
    focus_key(a,SDLK_RETURN,0); assert(!a->article_nav.keyboard && !strcmp(a->active,names[1]));
    assert(!ce_document_is_modified(a->doc) && !strcmp(ce_document_text(a->doc),"A note"));

    /* A touch on C is still down when A is saved. B now occupies the point
     * originally pressed, so releasing must leave the open manuscript alone. */
    for(size_t i=0;i<3;i++) note_time_fixture_set(a->notes_root,names[i],clock_ms+modified[i]*1000);
    assert(refresh_files(a)); sort_expect_rows(a,"EDBCA");
    assert(load_saved_note(a,names[0]) && edit_replace(a,0,0,"touch ")); sync_view(a); mark_changed(a);
    assert(SDL_SetWindowSize(a->window,320,640)); a->sidebar=a->sidebar_manual=true; layout(a);
    float x=a->sidebar_area.x+40,y=a->sidebar_area.y+SIDEBAR_LIST_TOP+3.5f*ARTICLE_ROW_HEIGHT-a->sidebar_scroll;
    assert(article_list_visible(a) && !strcmp(sort_row_name(a,article_at(a,x,y)),names[2]));
    finger(a,SDL_EVENT_FINGER_DOWN,x,y);
    assert(save_document(a)); sort_expect_rows(a,"EDABC");
    assert(!strcmp(sort_row_name(a,article_at(a,x,y)),names[1]));
    finger(a,SDL_EVENT_FINGER_UP,x,y);
    assert(!strcmp(a->active,names[0]) && !a->article_nav.pending);
    finger(a,SDL_EVENT_FINGER_DOWN,x,y); finger(a,SDL_EVENT_FINGER_UP,x,y);
    assert(!strcmp(a->active,names[1]) && !a->article_nav.pending);

    manager_show(a,0); focus_key(a,SDLK_S,0); assert(!a->sort_modified);
    manager_action(a,MAN_CLEAR_FILTER); manager_close(a);
    assert(load_saved_note(a,original)); free(original);
    for(size_t i=0;i<SDL_arraysize(names);i++) assert(note_store_delete(&a->store,names[i])==NOTE_OK);
    assert(refresh_files(a));
}
