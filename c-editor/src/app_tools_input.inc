/* The menu owns pointer and keyboard input while it is open. Selection and
 * scroll remain in the manuscript until a command changes them. */
static void tools_select_group(App *a,int group) {
    a->tools_group=group;
    a->tools_selected=0;
    for(int i=0;i<tools_count(group);i++) {
        if(tool_state(a,tools_action(group,i))!=TOOL_DISABLED) {
            a->tools_selected=i;
            break;
        }
    }
    a->tools_scroll=0;
    tools_layout(a);
    tools_reveal(a);
}

static void tools_set_open(App *a,bool open) {
    if(open==a->tools) return;
    if(open) {
        if(!position_cancel_preedit(a)) return;
        a->tools_restore_input=a->edit->has_focus;
        EditBox_SetFocus(a->edit,false);
        a->touch_menu_visible=false;
        if(!a->active) a->tools_group=3;
    } else if(a->tools_restore_input && a->active)
        EditBox_SetFocus(a->edit,true);
    a->tools=open;
    a->tools_pointer=false;
    a->redraw=true;
    layout(a);
    if(open) {
        if(tool_state(a,tools_action(a->tools_group,a->tools_selected))==TOOL_DISABLED)
            tools_select_group(a,a->tools_group);
        else tools_reveal(a);
    }
}

static void tools_run_action(App *a,Action selected) {
    if(tool_state(a,selected)==TOOL_DISABLED) return;
    tools_set_open(a,false);
    action(a,selected);
    layout(a);
    if(a->prompt_mode!=PROMPT_NONE?a->prompt->has_focus:a->edit->has_focus)
        platform_web_input_request_focus();
}

/* The manuscript and its menu use the same editing accelerators. */
static bool writing_shortcut_action(const SDL_KeyboardEvent *key,Action *cmd) {
    if(key->mod&SDL_KMOD_ALT) return false;
    switch(key->key) {
        case SDLK_PLUS: case SDLK_EQUALS: case SDLK_KP_PLUS:
            if(key->mod&SDL_KMOD_ALT) return false;
            *cmd=ACT_ZOOM_IN; break;
        case SDLK_MINUS: case SDLK_KP_MINUS:
            if(key->mod&(SDL_KMOD_ALT|SDL_KMOD_SHIFT)) return false;
            *cmd=ACT_ZOOM_OUT; break;
        case SDLK_0: case SDLK_KP_0:
            if(key->mod&(SDL_KMOD_ALT|SDL_KMOD_SHIFT)) return false;
            *cmd=ACT_ZOOM_RESET; break;
        case SDLK_N: *cmd=ACT_NEW; break;
        case SDLK_S: *cmd=ACT_SAVE; break;
        case SDLK_Z: *cmd=key->mod&SDL_KMOD_SHIFT?ACT_REDO:ACT_UNDO; break;
        case SDLK_Y: *cmd=ACT_REDO; break;
        case SDLK_B: *cmd=ACT_BOLD; break;
        case SDLK_I: *cmd=ACT_ITALIC; break;
        case SDLK_U: *cmd=ACT_UNDERLINE; break;
        case SDLK_H: *cmd=ACT_REPLACE; break;
        case SDLK_F: *cmd=ACT_FIND; break;
        case SDLK_K: *cmd=ACT_LINK; break;
        default: return false;
    }
    return true;
}

static void tools_move(App *a,int from,int step) {
    for(int i=from;i>=0 && i<tools_count(a->tools_group);i+=step) {
        if(tool_state(a,tools_action(a->tools_group,i))!=TOOL_DISABLED) {
            a->tools_selected=i;
            tools_reveal(a);
            return;
        }
    }
}

static bool tools_event(App *a,const SDL_Event *e) {
    if(e->type==SDL_EVENT_KEY_DOWN) {
        SDL_Keycode key=e->key.key;
        bool command=e->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI),shift=e->key.mod&SDL_KMOD_SHIFT,alt=e->key.mod&SDL_KMOD_ALT;
        a->tools_pointer=false;
        if(key==SDLK_ESCAPE || (command && shift && !alt && key==SDLK_T)) {
            if(!e->key.repeat) tools_set_open(a,false);
            return true;
        }
        /* Let workspace navigation, heading levels and search use their normal
         * handlers after restoring the editor's original selection and focus. */
        bool workspace=command && !alt && (key==SDLK_P || key==SDLK_G ||
            (shift && (key==SDLK_E || key==SDLK_F || key==SDLK_H || key==SDLK_L || key==SDLK_M || key==SDLK_O)));
        if(workspace || (command && alt && key>=SDLK_0 && key<=SDLK_6) ||
           (!alt && (key==SDLK_F3 || (!command && key==SDLK_F8)))) {
            if(e->key.repeat) return true;
            tools_set_open(a,false);
            return false;
        }
        Action cmd;
        if(command && !alt && writing_shortcut_action(&e->key,&cmd)) {
            if(!e->key.repeat) tools_run_action(a,cmd);
            return true;
        }
        int i=a->tools_selected,last=tools_count(a->tools_group)-1;
        switch(key) {
            case SDLK_TAB:
                tools_select_group(a,(a->tools_group+((e->key.mod&SDL_KMOD_SHIFT)?TOOLS_GROUP_COUNT-1:1))%TOOLS_GROUP_COUNT);
                break;
            case SDLK_RIGHT: tools_move(a,i+1,1); break;
            case SDLK_LEFT: tools_move(a,i-1,-1); break;
            case SDLK_DOWN: if(i<last) tools_move(a,SDL_min(i+2,last),2); break;
            case SDLK_UP: if(i>0) tools_move(a,SDL_max(i-2,0),-2); break;
            case SDLK_HOME: tools_move(a,0,1); break;
            case SDLK_END: tools_move(a,last,-1); break;
            case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE:
                if(!e->key.repeat) tools_run_action(a,tools_action(a->tools_group,i));
                break;
        }
        return true;
    }
    if(e->type==SDL_EVENT_MOUSE_WHEEL) {
        a->tools_pointer=false;
        if(contains(a->tools_list,e->wheel.mouse_x,e->wheel.mouse_y)) {
            float dy=e->wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-e->wheel.y:e->wheel.y;
            tools_scroll_to(a,a->tools_scroll-dy*TOOLS_ROW_HEIGHT);
        }
        return true;
    }
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button==SDL_BUTTON_LEFT) {
        a->tools_pointer=true;
        a->tools_moved=false;
        a->tools_press_x=e->button.x; a->tools_press_y=e->button.y;
        a->tools_press_scroll=a->tools_scroll;
        a->tools_pressed_tab=tools_hit_tab(a,e->button.x,e->button.y);
        a->tools_pressed_item=tools_hit_item(a,e->button.x,e->button.y);
        a->tools_pressed_outside=!contains(a->tools_panel,e->button.x,e->button.y);
        return true;
    }
    if(e->type==SDL_EVENT_MOUSE_MOTION && a->tools_pointer) {
        float dx=e->motion.x-a->tools_press_x,dy=e->motion.y-a->tools_press_y;
        if(SDL_fabsf(dx)>=CE_TOUCH_SLOP || SDL_fabsf(dy)>=CE_TOUCH_SLOP) a->tools_moved=true;
        if(a->tools_moved && contains(a->tools_list,a->tools_press_x,a->tools_press_y))
            tools_scroll_to(a,a->tools_press_scroll-dy);
        return true;
    }
    if(e->type==SDL_EVENT_MOUSE_BUTTON_UP && e->button.button==SDL_BUTTON_LEFT && a->tools_pointer) {
        a->tools_pointer=false;
        float x=e->button.x,y=e->button.y;
        if(a->tools_moved || SDL_fabsf(x-a->tools_press_x)>=CE_TOUCH_SLOP ||
           SDL_fabsf(y-a->tools_press_y)>=CE_TOUCH_SLOP) return true;
        int tab=tools_hit_tab(a,x,y),item=tools_hit_item(a,x,y);
        if(tab>=0 && tab==a->tools_pressed_tab) tools_select_group(a,tab);
        else if(item>=0 && item==a->tools_pressed_item &&
                tool_state(a,tools_action(a->tools_group,item))!=TOOL_DISABLED) {
            a->tools_selected=item;
            tools_run_action(a,tools_action(a->tools_group,item));
        } else if(!contains(a->tools_panel,x,y) && a->tools_pressed_outside) {
            tools_set_open(a,false);
            if(a->edit->has_focus) platform_web_input_request_focus();
        }
        return true;
    }
    return e->type==SDL_EVENT_MOUSE_BUTTON_DOWN || e->type==SDL_EVENT_MOUSE_BUTTON_UP ||
        e->type==SDL_EVENT_MOUSE_MOTION || e->type==SDL_EVENT_KEY_UP ||
        e->type==SDL_EVENT_TEXT_INPUT || e->type==SDL_EVENT_TEXT_EDITING;
}
