static void outline_timed_finger(App *a,SDL_EventType type,float x,float y,Uint64 captured) {
    int w,h; float wx,wy;
    assert(SDL_GetWindowSize(a->window,&w,&h) && SDL_RenderCoordinatesToWindow(a->renderer,x,y,&wx,&wy));
    SDL_Event e={0}; e.type=type; e.tfinger.timestamp=captured*1000000;
    e.tfinger.windowID=SDL_GetWindowID(a->window); e.tfinger.touchID=4; e.tfinger.fingerID=7;
    e.tfinger.x=wx/w; e.tfinger.y=wy/h;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
}

static void outline_clock_checks(App *a) {
    if(outline_is_visible(a)) outline_close(a,false);
    assert(SDL_SetWindowSize(a->window,320,640));
    char html[4096]="<p>Intro</p><h1>Tide</h1><p>Harbor</p>";
    for(int i=0;i<18;i++) SDL_strlcat(html,"<h1>Appendix</h1><p>Notes</p>",sizeof html);
    assert(ce_document_import(a->doc,html,CE_FORMAT_HTML,NULL,0)); sync_view(a);
    touch_cancel(a); outline_now=SDL_GetTicks()+2000;
    for(int scenario=0;scenario<5;scenario++) {
        if(outline_is_visible(a)) outline_close(a,false);
        a->edit->cursor=a->edit->highlight2=1; a->edit->highlight1=4;
        EditBox_SetFocus(a->edit,true); layout(a);
        outline_test_key(a,SDLK_O,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); outline_test_key(a,SDLK_HOME,0);
        assert(a->outline_keyboard && !a->edit->has_focus);
        SDL_FRect list=outline_list_box(a);
        float x=list.x+110,y=list.y+16;
        Uint64 down=outline_now+=1000;
        outline_timed_finger(a,SDL_EVENT_FINGER_DOWN,x,y,down);
        assert(a->outline_view.pointer && a->outline_view.hold_title);
        outline_now+=700;
        if(scenario) {
            assert(SDL_AppIterate(a)==SDL_APP_CONTINUE);
            outline_assert_selection(a,"Tide\nHarbor");
        }
        if(scenario==2) {
            outline_timed_finger(a,SDL_EVENT_FINGER_MOTION,x,y-28,down+40);
            outline_timed_finger(a,SDL_EVENT_FINGER_UP,x,y-28,down+59);
            assert(a->outline_keyboard && outline_is_visible(a) && !a->edit->has_focus);
            assert(a->edit->cursor==1 && a->edit->highlight1==4 && a->edit->highlight2==1 && a->sidebar_scroll==28);
        } else if(scenario==3) {
            outline_test_key(a,SDLK_RIGHT,SDL_KMOD_SHIFT);
            int cursor=a->edit->cursor,h1=a->edit->highlight1,h2=a->edit->highlight2;
            outline_timed_finger(a,SDL_EVENT_FINGER_UP,x,y,down+59);
            assert(a->edit->cursor==cursor && a->edit->highlight1==h1 && a->edit->highlight2==h2);
        } else {
            outline_timed_finger(a,SDL_EVENT_FINGER_UP,x,y,down+(scenario==4?650:59));
            if(scenario==4) outline_assert_selection(a,"Tide\nHarbor");
            else {
                size_t start,end; get_selection(a,&start,&end);
                assert(start==end && start==strlen("Intro\n") && a->edit->has_focus && !outline_is_visible(a));
            }
        }
    }
    touch_cancel(a); outline_now=0;
}
