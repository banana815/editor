/* The highlighted candidate is independent of the open manuscript. Selection
 * becomes a document switch only when the user activates an article. */
static void article_list_reveal(App *a,size_t row) {
    if(row>=a->visible_count || !article_list_visible(a)) return;
    float h=SDL_max(1,a->sidebar_area.h-SIDEBAR_LIST_TOP);
    float y=(float)row*ARTICLE_ROW_HEIGHT;
    if(y<a->sidebar_scroll) a->sidebar_scroll=y;
    else if(y+ARTICLE_ROW_HEIGHT>a->sidebar_scroll+h)
        a->sidebar_scroll=SDL_min(y,y+ARTICLE_ROW_HEIGHT-h);
}

static void article_list_leave(App *a) {
    ArticleNavigation *nav=&a->article_nav;
    if(!nav->keyboard) return;
    nav->keyboard=nav->pending=nav->outside=false;
    a->sidebar=nav->previous_sidebar;
    a->sidebar_manual=nav->previous_manual;
    if(a->focus) a->sidebar_scroll=nav->focus_scroll;
    else if(a->width<700) a->sidebar=false;
    if(nav->restore_input && a->active) EditBox_SetFocus(a->edit,true);
    nav->restore_input=false;
    a->redraw=true;
    layout(a);
}

static void article_list_dismiss(App *a) {
    article_list_leave(a);
    if(a->edit->has_focus) platform_web_input_request_focus();
}

static void article_list_begin(App *a) {
    ArticleNavigation *nav=&a->article_nav;
    if(nav->keyboard || !position_cancel_preedit(a)) return;
    if(outline_is_visible(a)) outline_close(a,true);
    if(preview_visible(a)) {
        float available=a->width-SDL_min(a->sidebar_width,a->width*.72f);
        if(a->focus || available<760) preview_close(a); else preview_release_keyboard(a);
    }
    editing_break(a);
    nav->previous_sidebar=a->sidebar; nav->previous_manual=a->sidebar_manual;
    nav->focus_scroll=a->sidebar_scroll;
    nav->restore_input=a->edit->has_focus; nav->keyboard=true;
    nav->selected=article_find_row(&a->files,a->visible_files,a->visible_count,a->active);
    if(nav->selected==SIZE_MAX) nav->selected=0;
    if(!a->focus) { a->sidebar=true; a->sidebar_manual=true; }
    a->touch_menu_visible=false;
    EditBox_SetFocus(a->edit,false);
    layout(a); article_list_reveal(a,nav->selected);
}

static void article_list_open(App *a,size_t row) {
    if(row>=a->visible_count) return;
    if(!a->article_nav.keyboard) article_list_begin(a);
    ArticleNavigation *nav=&a->article_nav;
    if(!nav->keyboard) return;
    nav->selected=row; nav->pending=false;
    article_list_reveal(a,row);
    const char *name=a->files.names[a->visible_files[row].file];
    if(!a->active || strcmp(a->active,name)) {
        if(a->saving || platform_persist_pending() || !save_document(a)) {
            nav->pending=a->saving || platform_persist_pending();
            if(nav->pending) passive_message(a,"保存完成后将打开所选文章");
            return;
        }
        if(!load_saved_note(a,name)) return;
    }
    nav->restore_input=true;
    article_list_dismiss(a);
    article_list_reveal(a,nav->selected);
}

static void article_list_tick(App *a) {
    ArticleNavigation *nav=&a->article_nav;
    if(!nav->pending || a->saving || platform_persist_pending()) return;
    nav->pending=false;
    if(nav->keyboard && !a->persistence_error) article_list_open(a,nav->selected);
}

static bool article_adjacent_event(App *a,const SDL_Event *e) {
    if(e->type!=SDL_EVENT_KEY_DOWN || (e->key.key!=SDLK_UP && e->key.key!=SDLK_DOWN) ||
       !a->active || !a->edit->has_focus) return false;
    SDL_Keymod mod=e->key.mod;
    bool ctrl=(mod&SDL_KMOD_CTRL)!=0,gui=(mod&SDL_KMOD_GUI)!=0;
    if(ctrl==gui || !(mod&SDL_KMOD_ALT) || (mod&(SDL_KMOD_SHIFT|SDL_KMOD_MODE|SDL_KMOD_LEVEL5))) return false;
    if(e->key.repeat || !article_switch_available(a) || article_switch_blocked(a)) return true;
    size_t row=article_find_row(&a->files,a->visible_files,a->visible_count,a->active);
    if(row==SIZE_MAX) return true;
    bool next=e->key.key==SDLK_DOWN;
    if(next?row+1<a->visible_count:row>0) {
        size_t target=next?row+1:row-1;
        article_switch_request(a,next?1:-1,a->files.names[a->visible_files[target].file]);
    }
    return true;
}

static bool article_list_event(App *a,const SDL_Event *e) {
    ArticleNavigation *nav=&a->article_nav;
    if(!nav->keyboard) return false;
    if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST) { nav->outside=false; return false; }
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button==SDL_BUTTON_LEFT &&
       !contains(a->sidebar_area,e->button.x,e->button.y) && e->button.y>=a->sidebar_area.y) {
        if(a->focus || a->width<700) {
            nav->outside=true; nav->outside_start=(SDL_FPoint){e->button.x,e->button.y};
            return true;
        }
        article_list_leave(a);
        return false;
    }
    if(nav->outside) {
        if(e->type==SDL_EVENT_MOUSE_MOTION) return true;
        if(e->type==SDL_EVENT_MOUSE_BUTTON_UP) {
            nav->outside=false;
            if(e->button.button==SDL_BUTTON_LEFT && !contains(a->sidebar_area,e->button.x,e->button.y) &&
               SDL_fabsf(e->button.x-nav->outside_start.x)<CE_TOUCH_SLOP &&
               SDL_fabsf(e->button.y-nav->outside_start.y)<CE_TOUCH_SLOP) article_list_dismiss(a);
            return true;
        }
    }
    if(e->type!=SDL_EVENT_KEY_DOWN)
        return e->type==SDL_EVENT_KEY_UP || e->type==SDL_EVENT_TEXT_INPUT || e->type==SDL_EVENT_TEXT_EDITING;
    SDL_Keycode key=e->key.key;
    bool command=e->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI),shift=e->key.mod&SDL_KMOD_SHIFT;
    if(command || (e->key.mod&SDL_KMOD_ALT)) {
        if(command && !(e->key.mod&SDL_KMOD_ALT) && (key==SDLK_P ||
           (shift && (key==SDLK_F || key==SDLK_O || key==SDLK_T || key==SDLK_E || key==SDLK_M)))) {
            article_list_leave(a); return false;
        }
        return true;
    }
    if(key==SDLK_ESCAPE || key==SDLK_TAB) {
        if(!e->key.repeat) article_list_dismiss(a);
        return true;
    }
    if(!a->visible_count) return true;
    size_t row=SDL_min(nav->selected,a->visible_count-1),last=a->visible_count-1;
    size_t page=(size_t)SDL_max(1,(a->sidebar_area.h-SIDEBAR_LIST_TOP)/ARTICLE_ROW_HEIGHT);
    switch(key) {
        case SDLK_UP: if(row) row--; break;
        case SDLK_DOWN: if(row<last) row++; break;
        case SDLK_HOME: row=0; break;
        case SDLK_END: row=last; break;
        case SDLK_PAGEUP: row=row>page?row-page:0; break;
        case SDLK_PAGEDOWN: row+=SDL_min(page,last-row); break;
        case SDLK_RETURN: case SDLK_KP_ENTER:
            if(!e->key.repeat) article_list_open(a,row);
            return true;
        default: return true;
    }
    nav->pending=false; nav->selected=row;
    article_list_reveal(a,row);
    return true;
}
