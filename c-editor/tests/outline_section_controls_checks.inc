static void outline_assert_selection(App *a,const char *expected) {
    size_t start,end; get_selection(a,&start,&end);
    assert(end-start==strlen(expected) && !memcmp(ce_document_text(a->doc)+start,expected,end-start));
    assert(a->edit->has_focus && !a->outline_keyboard);
}
static void outline_section_controls_checks(App *a,const char *root) {
    char html[4096]="<p>前言</p><h1>卷首</h1><p>序</p><h2>甲</h2><p>潮水</p><h3>晨</h3>"
                    "<p>晨画</p><h2>乙</h2><p>青苔</p><h2>丙</h2><p>秋雨</p><h1>卷末</h1><p>终</p>";
    for(int i=0;i<12;i++) SDL_strlcat(html,"<h1>附录</h1><p>抄本</p>",sizeof html);
    const char *section_a="甲\n潮水\n晨\n晨画";
    if(outline_is_visible(a)) outline_close(a,false);
    assert(note_store_upsert(&a->store,a->active,html,strlen(html))==NOTE_OK);
    assert(ce_document_import(a->doc,html,CE_FORMAT_HTML,NULL,0));
    sync_view(a); a->edit->cursor=0; EditBox_SetFocus(a->edit,true); reveal_cursor(a);
    assert(SDL_SetWindowSize(a->window,320,640)); layout(a);
    outline_test_key(a,SDLK_O,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    OutlineView *v=&a->outline_view;
    outline_test_key(a,SDLK_HOME,0); outline_test_key(a,SDLK_DOWN,0); outline_test_key(a,SDLK_LEFT,0);
    assert(v->selected==1 && v->folded[v->visible[1]]);
    SDL_FRect header=outline_section_button(a);
    assert(header.w>=44 && header.h==44 && header.x+header.w<=a->sidebar_area.w);
    assert(header.y+header.h<=outline_list_box(a).y);
    float hx=header.x+header.w/2,hy=header.y+header.h/2;
    screenshot(a,root,"outline-section-phone");
    outline_test_finger(a,SDL_EVENT_FINGER_DOWN,hx,hy);
    outline_test_finger(a,SDL_EVENT_FINGER_UP,hx,hy);
    outline_assert_selection(a,section_a); assert(!outline_is_visible(a));

    outline_test_key(a,SDLK_O,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    outline_test_key(a,SDLK_HOME,0); outline_test_key(a,SDLK_DOWN,0);
    uint64_t revision=ce_document_revision(a->doc),heading=v->index.entries[v->visible[1]].key;
    outline_test_key(a,SDLK_UP,SDL_KMOD_ALT); assert(ce_document_revision(a->doc)==revision && v->selected==1);
    outline_test_key(a,SDLK_DOWN,SDL_KMOD_ALT);
    assert(a->outline_keyboard && !a->edit->has_focus && v->index.entries[v->visible[v->selected]].key==heading);
    assert(strstr(ce_document_text(a->doc),"卷首\n序\n乙\n青苔\n甲\n潮水\n晨\n晨画\n丙"));
    outline_test_key(a,SDLK_UP,SDL_KMOD_ALT);
    assert(v->selected==1 && a->outline_keyboard && strstr(ce_document_text(a->doc),"卷首\n序\n甲\n潮水\n晨\n晨画\n乙"));
    outline_test_key(a,SDLK_KP_ENTER,SDL_KMOD_SHIFT); outline_assert_selection(a,section_a);
    action(a,ACT_UNDO); assert(strstr(ce_document_text(a->doc),"卷首\n序\n乙\n青苔\n甲"));
    action(a,ACT_REDO); assert(strstr(ce_document_text(a->doc),"卷首\n序\n甲\n潮水\n晨\n晨画\n乙"));

    size_t last=ce_document_length(a->doc);
    assert(edit_replace(a,last,last,"!")); sync_view(a); mark_changed(a);
    assert(ce_document_is_modified(a->doc));
    outline_test_key(a,SDLK_O,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); outline_test_key(a,SDLK_HOME,0);
    SDL_FRect list=outline_list_box(a);
    float x=list.x+100,y=list.y+2*OUTLINE_ROW_HEIGHT+16; /* 乙 follows folded 甲 */
    assert(v->visible[2]==3);
    outline_test_finger(a,SDL_EVENT_FINGER_DOWN,x,y);
    assert(v->pointer && v->hold_title);
    uint64_t contents=ce_document_content_revision(a->doc);
    revision=ce_document_revision(a->doc);
    assert(save_document(a) && ce_document_content_revision(a->doc)==contents && ce_document_revision(a->doc)>revision);
    assert(!ce_document_is_modified(a->doc));
    assert(outline_refresh(a) && v->pointer);
    SDL_Delay(CE_TOUCH_LONG_PRESS_MS+15);
    assert(SDL_AppIterate(a)==SDL_APP_CONTINUE); outline_assert_selection(a,"乙\n青苔");
    outline_test_finger(a,SDL_EVENT_FINGER_UP,x,y); outline_assert_selection(a,"乙\n青苔");
    outline_test_key(a,SDLK_O,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); outline_test_key(a,SDLK_HOME,0);
    size_t old_start,old_end; get_selection(a,&old_start,&old_end);
    outline_test_finger(a,SDL_EVENT_FINGER_DOWN,x,y);
    outline_test_finger(a,SDL_EVENT_FINGER_MOTION,x,y-49);
    SDL_Delay(CE_TOUCH_LONG_PRESS_MS+15); assert(SDL_AppIterate(a)==SDL_APP_CONTINUE);
    assert(a->outline_keyboard && v->pointer && v->moved && a->sidebar_scroll>0);
    outline_test_finger(a,SDL_EVENT_FINGER_UP,x,y-49);
    size_t start,end; get_selection(a,&start,&end); assert(start==old_start && end==old_end && a->outline_keyboard);
    outline_test_key(a,SDLK_HOME,0);
    outline_test_finger(a,SDL_EVENT_FINGER_DOWN,x,y); outline_test_key(a,SDLK_ESCAPE,0);
    outline_test_finger(a,SDL_EVENT_FINGER_UP,x,y);
    outline_assert_selection(a,"乙\n青苔");

    assert(SDL_SetWindowSize(a->window,1100,760)); layout(a);
    outline_test_key(a,SDLK_O,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); outline_test_key(a,SDLK_HOME,0);
    outline_test_key(a,SDLK_ESCAPE,0); assert(!a->outline_keyboard && outline_is_visible(a));
    assert(ce_document_find(a->doc,"秋雨",0,false,&start,&end));
    a->edit->cursor=(int)start; a->edit->highlight1=a->edit->highlight2=-1; reveal_cursor(a);
    header=outline_section_button(a); click(a,header.x+20,header.y+20);
    outline_assert_selection(a,"丙\n秋雨"); assert(outline_is_visible(a));

    /* Adjacent headings in different rich-text containers cannot swap. */
    outline_close(a,false);
    const char *mixed="<h1>外部</h1><p>文字</p><ul><li><h1>列表内</h1><p>项目</p></li></ul>";
    assert(ce_document_import(a->doc,mixed,CE_FORMAT_HTML,NULL,0)); sync_view(a);
    a->edit->cursor=0; reveal_cursor(a); outline_test_key(a,SDLK_O,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); outline_test_key(a,SDLK_HOME,0);
    assert(v->count==2); revision=ce_document_revision(a->doc);
    outline_test_key(a,SDLK_DOWN,SDL_KMOD_ALT);
    assert(a->outline_keyboard && v->selected==0 && ce_document_revision(a->doc)==revision && !ce_document_can_undo(a->doc));
    outline_close(a,false);
}
