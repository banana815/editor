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

static void article_date_pixels(App *a) {
    char date[11],reference[11];
    SDL_DateTime local;
    const int64_t milliseconds[]={0,-1,-1001};
    const int seconds[]={0,-1,-2};
    for(size_t i=0;i<SDL_arraysize(seconds);i++) {
        assert(SDL_TimeToDateTime(seconds[i]*SDL_NS_PER_SECOND,&local,true));
        assert(SDL_snprintf(reference,sizeof reference,"%04d-%02d-%02d",local.year,local.month,local.day)==10);
        assert(article_modified_date(milliseconds[i],date) && !strcmp(date,reference));
    }
    assert(!article_modified_date(INT64_MIN,date) && !article_modified_date(INT64_MAX,date));

    /* The first row is pinned, with a long status. At the minimum sidebar
     * width, the complete date must still paint exactly like the reference. */
    float width=a->sidebar_width;
    a->sidebar=a->sidebar_manual=true; a->sidebar_width=150; layout(a);
    assert(a->sort_modified && !strcmp(sort_row_name(a,0),"sort-E.txt"));
    time_t stamp=1700000030; struct tm *expected=localtime(&stamp);
    assert(expected && strftime(reference,sizeof reference,"%Y-%m-%d",expected)==10);
    int w=ui_label_width(a,a->caption_font,reference);
    SDL_FRect box={a->sidebar_area.w-16-w,a->sidebar_area.y+SIDEBAR_LIST_TOP+48,(float)w,22};
    SDL_Rect crop={(int)box.x,(int)box.y,w,22}; assert(crop.x>26);
    draw_sidebar(a,paper(a),ink(a));
    SDL_Surface *actual=SDL_RenderReadPixels(a->renderer,&crop); assert(actual);
    fill(a,box,paper(a)); small_label(a,reference,box,secondary_ink(a));
    SDL_Surface *label=SDL_RenderReadPixels(a->renderer,&crop); assert(label && label->pitch==actual->pitch);
    assert(!memcmp(label->pixels,actual->pixels,(size_t)label->pitch*label->h));
    SDL_DestroySurface(label);

    a->sort_modified=false;
    draw_sidebar(a,paper(a),ink(a));
    SDL_Surface *ordinary=SDL_RenderReadPixels(a->renderer,&crop); assert(ordinary && ordinary->pitch==actual->pitch);
    assert(memcmp(ordinary->pixels,actual->pixels,(size_t)actual->pitch*actual->h));
    a->sort_modified=true;
    int64_t *times=a->files.modified_ms; a->files.modified_ms=NULL;
    draw_sidebar(a,paper(a),ink(a));
    SDL_Surface *absent=SDL_RenderReadPixels(a->renderer,&crop); assert(absent && absent->pitch==ordinary->pitch);
    assert(!memcmp(absent->pixels,ordinary->pixels,(size_t)ordinary->pitch*ordinary->h));
    a->files.modified_ms=times;
    SDL_DestroySurface(absent); SDL_DestroySurface(ordinary); SDL_DestroySurface(actual);
    a->sidebar_width=width; layout(a);
}

static void article_adjacent_checks(App *a,const char **names,const char *outside) {
    SDL_Keymod ctrl_alt=SDL_KMOD_CTRL|SDL_KMOD_ALT,cmd_alt=SDL_KMOD_GUI|SDL_KMOD_ALT;
    assert(load_saved_note(a,outside)); focus_key(a,SDLK_DOWN,ctrl_alt);
    assert(!strcmp(a->active,outside)); /* The current article is filtered out. */

    char manuscript[8192]="";
    for(int i=0;i<72;i++) SDL_strlcat(manuscript,"Dawn at the pier. 港口又亮了。\n",sizeof manuscript);
    assert(note_store_save(&a->store,names[2],manuscript,strlen(manuscript))==NOTE_OK);
    for(size_t i=0;i<3;i++) note_time_fixture_set(a->notes_root,names[i],1700000000000LL+(int64_t)i*1000);
    assert(refresh_files(a)); sort_expect_rows(a,"EDCBA");
    assert(load_saved_note(a,names[2]));
    action(a,ACT_FOCUS);
    a->edit->highlight1=8; a->edit->cursor=a->edit->highlight2=2;
    scroll_editor_to(a,320); a->scroll_manual=true; float scroll=a->scroll;
    assert(scroll>0 && load_saved_note(a,names[1]));
    assert(edit_replace(a,0,0,"校")); sync_view(a); mark_changed(a);
    focus_key(a,SDLK_UP,ctrl_alt); /* Saving B moves it ahead of C. */
    sort_expect_rows(a,"EDBCA");
    assert(!strcmp(a->active,names[2]) && a->focus && a->edit->has_focus && !article_list_visible(a));
    assert(a->edit->cursor==2 && a->edit->highlight1==8 && a->edit->highlight2==2);
    assert(a->scroll_manual && SDL_fabsf(a->scroll-scroll)<1);
    focus_key(a,SDLK_LEFTBRACKET,SDL_KMOD_CTRL);
    assert(!strcmp(a->active,names[1]) && !strncmp(ce_document_text(a->doc),"校",3));

    /* Cross the pinned boundary and stop at the first article. */
    focus_key(a,SDLK_UP,cmd_alt); assert(!strcmp(a->active,names[3]));
    focus_key(a,SDLK_UP,ctrl_alt); assert(!strcmp(a->active,names[4]));
    uint64_t revision=ce_document_revision(a->doc);
    focus_key(a,SDLK_UP,ctrl_alt); assert(ce_document_revision(a->doc)==revision);
    SDL_Event e; SDL_zero(e); e.type=SDL_EVENT_KEY_DOWN; e.key.key=SDLK_DOWN; e.key.mod=cmd_alt; e.key.repeat=true;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE && !strcmp(a->active,names[4]));
    focus_key(a,SDLK_DOWN,ctrl_alt|SDL_KMOD_GUI); focus_key(a,SDLK_DOWN,cmd_alt|SDL_KMOD_SHIFT);
    assert(!strcmp(a->active,names[4]));
    SDL_zero(e); e.type=SDL_EVENT_TEXT_EDITING; e.edit.text="预编辑";
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE && a->edit->composition_snapshot);
    focus_key(a,SDLK_DOWN,ctrl_alt); assert(a->edit->composition_snapshot && !strcmp(a->active,names[4]));
    focus_key(a,SDLK_ESCAPE,0);
    action(a,ACT_TOOLS); focus_key(a,SDLK_DOWN,ctrl_alt);
    assert(a->tools && !strcmp(a->active,names[4])); focus_key(a,SDLK_ESCAPE,0);

    a->saving=true; focus_key(a,SDLK_DOWN,cmd_alt); assert(a->article_switch.direction);
    focus_key(a,SDLK_ESCAPE,0); assert(!a->article_switch.direction && a->focus);
    focus_key(a,SDLK_DOWN,ctrl_alt);
    SDL_zero(e); e.type=SDL_EVENT_TEXT_INPUT; e.text.text="留在本稿";
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
    a->saving=false; article_switch_tick(a);
    assert(!a->article_switch.direction && !strcmp(a->active,names[4]) && strstr(ce_document_text(a->doc),"留在本稿"));
    a->saving=true; focus_key(a,SDLK_DOWN,ctrl_alt);
    a->saving=false; a->persistence_error=true; article_switch_tick(a);
    assert(!a->article_switch.direction && !strcmp(a->active,names[4]));
    a->persistence_error=false;
    a->saving=true; focus_key(a,SDLK_DOWN,ctrl_alt);
    a->saving=false; article_switch_tick(a);
    assert(!strcmp(a->active,names[3]) && a->edit->has_focus);
    const char invalid[]={'a',0,'b'};
    assert(note_store_save(&a->store,names[4],invalid,sizeof invalid)==NOTE_OK);
    a->edit->highlight1=4; a->edit->cursor=a->edit->highlight2=2;
    revision=ce_document_revision(a->doc);
    focus_key(a,SDLK_UP,cmd_alt);
    assert(!strcmp(a->active,names[3]) && ce_document_revision(a->doc)==revision);
    assert(a->edit->cursor==2 && a->edit->highlight1==4 && a->edit->highlight2==2);
    action(a,ACT_FOCUS);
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

    article_date_pixels(a);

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

    article_adjacent_checks(a,names,original);
    manager_show(a,0); focus_key(a,SDLK_S,0); assert(!a->sort_modified);
    manager_action(a,MAN_CLEAR_FILTER); manager_close(a);
    assert(load_saved_note(a,original)); free(original);
    for(size_t i=0;i<SDL_arraysize(names);i++) assert(note_store_delete(&a->store,names[i])==NOTE_OK);
    assert(refresh_files(a));
}
