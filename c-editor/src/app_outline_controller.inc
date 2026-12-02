/* The regular workspace can keep the outline beside the writer. A drawer in
 * focus mode borrows the sidebar geometry and leaves its underlying mode intact. */
static void outline_release_input(App *a) {
    outline_cancel_pointer(a);
    a->outline_outside=false;
    if(a->outline_keyboard && a->outline_restore_input && a->active)
        EditBox_SetFocus(a->edit,true);
    a->outline_keyboard=false;
    a->outline_restore_input=false;
}

static void outline_close(App *a,bool restore_sidebar) {
    if(a->focus) a->sidebar_scroll=a->outline_focus_scroll;
    else {
        a->sidebar=restore_sidebar && a->width>=700 && a->outline_previous_sidebar;
        a->sidebar_manual=restore_sidebar?a->outline_previous_manual:true;
        a->outline=false;
        a->sidebar_scroll=a->outline_article_scroll;
    }
    outline_release_input(a);
    layout(a);
}

static void outline_leave_keyboard(App *a) {
    if(outline_is_visible(a) && outline_overlays(a)) outline_close(a,true);
    else {
        outline_release_input(a);
        layout(a);
    }
}

static void outline_return_to_manuscript(App *a) {
    outline_leave_keyboard(a);
    preview_return_to_writer(a);
}

static void outline_toggle(App *a) {
    if(outline_is_visible(a)) {
        outline_close(a,true);
        if(a->edit->has_focus) platform_web_input_request_focus();
        return;
    }
    if(!position_cancel_preedit(a)) return;
    if(a->focus) a->outline_focus_scroll=a->sidebar_scroll;
    else {
        a->outline_previous_sidebar=a->sidebar;
        a->outline_previous_manual=a->sidebar_manual;
        a->outline_article_scroll=a->sidebar_scroll;
        a->outline=true;
        a->sidebar=true;
        a->sidebar_manual=true;
    }
    a->outline_restore_input=a->edit->has_focus;
    a->outline_keyboard=true;
    a->sidebar_scroll=0;
    a->touch_menu_visible=false;
    EditBox_SetFocus(a->edit,false);
    layout(a);
    outline_select_context(a);
}

static bool outline_outside_event(App *a,const SDL_Event *e) {
    if(!outline_is_visible(a) || a->outline_view.pointer) return false;
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button==SDL_BUTTON_LEFT) {
        float x=e->button.x,y=e->button.y;
        if(contains(a->sidebar_area,x,y) || contains(a->outline_button,x,y)) return false;
        if(outline_overlays(a) && y>=a->sidebar_area.y) {
            a->outline_outside=true;
            a->outline_outside_start=(SDL_FPoint){x,y};
            return true;
        }
        if(a->outline_keyboard) outline_leave_keyboard(a);
    } else if(a->outline_outside) {
        if(e->type==SDL_EVENT_MOUSE_MOTION) return true;
        if(e->type==SDL_EVENT_MOUSE_BUTTON_UP && e->button.button==SDL_BUTTON_LEFT) {
            a->outline_outside=false;
            if(SDL_fabsf(e->button.x-a->outline_outside_start.x)<CE_TOUCH_SLOP &&
               SDL_fabsf(e->button.y-a->outline_outside_start.y)<CE_TOUCH_SLOP &&
               !contains(a->sidebar_area,e->button.x,e->button.y)) {
                outline_leave_keyboard(a);
                if(a->edit->has_focus) platform_web_input_request_focus();
            }
            return true;
        }
    }
    return false;
}
