#define SDL_MAIN_HANDLED 1
#define EditBox_SetText writing_test_set_text
#include "../src/app.c"
#undef EditBox_SetText
#undef main
#include <assert.h>

extern bool EditBox_SetText(EditBox *edit,const char *text);
static const char *reject_view_text;
bool writing_test_set_text(EditBox *edit,const char *text) {
    if(reject_view_text && !strcmp(reject_view_text,text)) { reject_view_text=NULL; return false; }
    return EditBox_SetText(edit,text);
}

static void reset_writing(App *a,const char *source,CeFormat format) {
    char error[512]; assert(ce_document_import(a->doc,source,format,error,sizeof error));
    ce_citation_session_free(a->citation_session); a->citation_session=NULL;
    citation_refresh(a); a->typing_mask=0; a->prompt_mode=PROMPT_NONE;
    sync_view(a); a->edit->cursor=0; EditBox_SetFocus(a->edit,true); layout(a);
}
static void writing_input(App *a,const char *text) {
    SDL_Event event; SDL_zero(event); event.type=SDL_EVENT_TEXT_INPUT; event.text.text=text;
    assert(SDL_AppEvent(a,&event)==SDL_APP_CONTINUE);
}
static void writing_key(App *a,SDL_Keycode code,SDL_Keymod mod) {
    SDL_Event event; SDL_zero(event); event.type=SDL_EVENT_KEY_DOWN; event.key.key=code; event.key.mod=mod;
    assert(SDL_AppEvent(a,&event)==SDL_APP_CONTINUE);
}
static void expect_block(App *a,size_t offset,CeBlockKind kind,unsigned level) {
    CeBlockInfo block; assert(ce_document_block_at(a->doc,offset,&block));
    assert(block.kind==kind); if(kind==CE_BLOCK_HEADING) assert(block.level==level);
}
static void expect_snapshot(App *a,const char *before) {
    char *now=ce_document_export_json(a->doc); assert(now && !strcmp(now,before)); free(now);
}
static void test_heading_keys(App *a) {
    for(unsigned level=1;level<=6;++level) {
        reset_writing(a,"<p><strong>中文</strong> title</p><p>tail</p>",CE_FORMAT_HTML);
        a->edit->cursor=6;
        char *before=ce_document_export_json(a->doc); assert(before);
        writing_key(a,SDLK_0+level,(level%2 ? SDL_KMOD_CTRL : SDL_KMOD_GUI)|SDL_KMOD_ALT);
        expect_block(a,0,CE_BLOCK_HEADING,level);
        expect_block(a,13,CE_BLOCK_PARAGRAPH,0);
        assert(a->edit->cursor==6 && ce_document_style_at(a->doc,0).marks&CE_MARK_BOLD);
        assert(!strcmp(ce_document_text(a->doc),"中文 title\ntail"));
        action(a,ACT_UNDO); expect_snapshot(a,before); assert(!ce_document_can_undo(a->doc));
        action(a,ACT_REDO); expect_block(a,0,CE_BLOCK_HEADING,level);
        writing_key(a,SDLK_0,SDL_KMOD_CTRL|SDL_KMOD_ALT); expect_block(a,0,CE_BLOCK_PARAGRAPH,0);
        free(before);
    }
    reset_writing(a,"first\nsecond\nlast",CE_FORMAT_TEXT);
    a->edit->highlight1=0; a->edit->highlight2=a->edit->cursor=12;
    writing_key(a,SDLK_3,SDL_KMOD_CTRL|SDL_KMOD_ALT);
    expect_block(a,0,CE_BLOCK_HEADING,3); expect_block(a,6,CE_BLOCK_HEADING,3);
    expect_block(a,13,CE_BLOCK_PARAGRAPH,0);
    assert(a->edit->highlight1==0 && a->edit->highlight2==12 && a->edit->cursor==12);
}
static void expect_alignment(App *a, size_t index, const char *alignment) {
    CeBlockInfo block;
    assert(ce_document_block_info(a->doc,index,&block) && !strcmp(block.alignment,alignment));
}
static void test_alignment_keys(App *a) {
    const struct { SDL_Keycode key; Action action; const char *alignment; } commands[] = {
        {SDLK_L,ACT_LEFT,"left"}, {SDLK_E,ACT_CENTER,"center"},
        {SDLK_R,ACT_RIGHT,"right"}, {SDLK_J,ACT_JUSTIFY,"justify"}
    };
    const char *source = "{\"type\":\"doc\",\"content\":["
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"中文\",\"marks\":[{\"type\":\"bold\"}]}]},"
        "{\"type\":\"codeBlock\",\"content\":[{\"type\":\"text\",\"text\":\"x\"}]},{\"type\":\"horizontalRule\"},"
        "{\"type\":\"heading\",\"attrs\":{\"textAlign\":\"right\",\"level\":2,\"legacy\":7},\"content\":[{\"type\":\"text\",\"text\":\"H\"}]},"
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"tail\"}]}]}";
    for (size_t i=0; i<SDL_arraysize(commands); ++i) {
        reset_writing(a,source,CE_FORMAT_JSON);
        char *before=ce_document_export_json(a->doc); assert(before);
        a->edit->cursor=3;
        writing_key(a,commands[i].key,(i<2?SDL_KMOD_ALT:0)|SDL_KMOD_LCTRL|SDL_KMOD_RSHIFT);
        expect_alignment(a,0,commands[i].alignment); expect_alignment(a,3,"right");
        assert(a->edit->cursor==3 && a->edit->highlight1==-1 && a->edit->highlight2==-1);
        action(a,ACT_UNDO); expect_snapshot(a,before);

        /* Backward selection through a heading, ending exactly at the next paragraph. */
        CeBlockInfo tail; assert(ce_document_block_info(a->doc,4,&tail));
        int end=(int)tail.start;
        a->edit->highlight1=end; a->edit->highlight2=a->edit->cursor=3;
        a->scroll=1000;
        writing_key(a,commands[i].key,(i<2?SDL_KMOD_ALT:0)|SDL_KMOD_RGUI|SDL_KMOD_LSHIFT);
        expect_alignment(a,0,commands[i].alignment); expect_alignment(a,3,commands[i].alignment);
        expect_alignment(a,1,""); expect_alignment(a,2,""); expect_alignment(a,4,"");
        assert(a->edit->highlight1==end && a->edit->highlight2==3 && a->edit->cursor==3);
        assert(ce_document_style_at(a->doc,0).marks & CE_MARK_BOLD);
        SDL_FRect caret; assert(EditBox_CaretRect(a->edit,3,&caret) && caret.y>=a->scroll);
        char *after=ce_document_export_json(a->doc); assert(after && strstr(after,"\"legacy\":7"));
        char status[sizeof a->status]; SDL_strlcpy(status,a->status,sizeof status);
        action(a,ACT_UNDO); expect_snapshot(a,before); assert(!ce_document_can_undo(a->doc));
        action(a,ACT_REDO); expect_snapshot(a,after); assert(!ce_document_can_redo(a->doc));

        action(a,ACT_UNDO);
        a->edit->highlight1=3; a->edit->highlight2=a->edit->cursor=end;
        a->scroll=1000;
        action(a,commands[i].action); expect_snapshot(a,after);
        assert(a->edit->highlight1==3 && a->edit->highlight2==end && a->edit->cursor==end);
        assert(EditBox_CaretRect(a->edit,end,&caret) && caret.y>=a->scroll);
        assert(*status && !strcmp(a->status,status));
        uint64_t revision=ce_document_revision(a->doc);
        writing_key(a,commands[i].key,(i<2?SDL_KMOD_ALT:0)|SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
        assert(ce_document_revision(a->doc)==revision);
        action(a,ACT_UNDO); expect_snapshot(a,before); assert(!ce_document_can_undo(a->doc));
        free(after); free(before);
    }
    reset_writing(a,"<pre><code>x</code></pre><hr>",CE_FORMAT_HTML);
    char *before=ce_document_export_json(a->doc); assert(before);
    a->edit->highlight1=0; a->edit->highlight2=a->edit->cursor=(int)ce_document_length(a->doc);
    writing_key(a,SDLK_E,SDL_KMOD_CTRL|SDL_KMOD_SHIFT|SDL_KMOD_ALT);
    expect_snapshot(a,before); assert(!ce_document_can_undo(a->doc) && !ce_document_is_modified(a->doc));
    free(before);
}
static void test_alignment_guards(App *a) {
    reset_writing(a,"body",CE_FORMAT_TEXT);
    char *before=ce_document_export_json(a->doc); assert(before);
    SDL_Keymod chord=SDL_KMOD_CTRL|SDL_KMOD_SHIFT;
    const SDL_Keymod ignored[]={0,SDL_KMOD_SHIFT,SDL_KMOD_CTRL,SDL_KMOD_GUI,chord|SDL_KMOD_ALT};
    for (size_t i=0; i<SDL_arraysize(ignored); ++i) writing_key(a,SDLK_R,ignored[i]);
    SDL_Event up; SDL_zero(up); up.type=SDL_EVENT_KEY_UP; up.key.key=SDLK_R; up.key.mod=chord;
    assert(SDL_AppEvent(a,&up)==SDL_APP_CONTINUE);
    char *active=a->active; a->active=NULL; writing_key(a,SDLK_R,chord); a->active=active;
    EditBox_SetFocus(a->edit,false); writing_key(a,SDLK_R,chord); EditBox_SetFocus(a->edit,true);

    show_prompt(a,PROMPT_FIND); writing_key(a,SDLK_R,chord); assert(a->prompt_mode==PROMPT_FIND); close_prompt(a);
    manager_show(a,0); writing_key(a,SDLK_R,chord); assert(a->manager_open); manager_close(a);
    assert(search_collect(a,"body")); writing_key(a,SDLK_R,chord); assert(a->search_open); search_close(a);
    library_show(a); writing_key(a,SDLK_R,chord); assert(a->library_open); library_close(a);

    SDL_Event ime; SDL_zero(ime); ime.type=SDL_EVENT_TEXT_EDITING; ime.edit.text="拼"; ime.edit.length=1;
    assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && a->edit->composition_length);
    writing_key(a,SDLK_R,chord); assert(a->edit->composition_snapshot);
    a->edit->composition_length=0; /* A pending snapshot alone still owns the key. */
    writing_key(a,SDLK_R,chord); assert(a->edit->composition_snapshot);
    assert(EditBox_CancelComposition(a->edit));
    expect_snapshot(a,before); assert(!ce_document_can_undo(a->doc) && !ce_document_is_modified(a->doc));
    free(before);
}
static void test_alignment_typing_boundary(App *a) {
    for (int toolbar=0; toolbar<=1; ++toolbar) {
        reset_writing(a,"",CE_FORMAT_TEXT);
        writing_input(a,"a"); assert(a->undo_typing);
        char *typed=ce_document_export_json(a->doc); assert(typed);
        if (toolbar) action(a,ACT_CENTER);
        else writing_key(a,SDLK_E,SDL_KMOD_CTRL|SDL_KMOD_SHIFT|SDL_KMOD_ALT);
        assert(!a->undo_typing);
        char *aligned=ce_document_export_json(a->doc); assert(aligned && strcmp(typed,aligned));
        writing_input(a,"b"); assert(!strcmp(ce_document_text(a->doc),"ab"));
        action(a,ACT_UNDO); expect_snapshot(a,aligned);
        action(a,ACT_UNDO); expect_snapshot(a,typed);
        action(a,ACT_UNDO); assert(!*ce_document_text(a->doc) && !ce_document_can_undo(a->doc));
        free(aligned); free(typed);
    }
}
static void test_markdown_headings(App *a) {
    for(unsigned level=1;level<=6;++level) {
        char prefix[7]; memset(prefix,'#',level); prefix[level]='\0';
        reset_writing(a,prefix,CE_FORMAT_TEXT); a->edit->cursor=(int)level;
        char *before=ce_document_export_json(a->doc); assert(before);
        writing_input(a," "); expect_block(a,0,CE_BLOCK_HEADING,level);
        assert(!*ce_document_text(a->doc) && a->edit->cursor==0);
        action(a,ACT_UNDO); expect_snapshot(a,before); assert(!ce_document_can_undo(a->doc));
        action(a,ACT_REDO); expect_block(a,0,CE_BLOCK_HEADING,level);
        writing_input(a,"文章🙂"); assert(!strcmp(ce_document_text(a->doc),"文章🙂"));
        expect_block(a,0,CE_BLOCK_HEADING,level); free(before);
    }
    reset_writing(a,"<p>intro</p><p>##<em>标题</em></p><p>tail</p>",CE_FORMAT_HTML);
    a->edit->cursor=8; writing_input(a," ");
    assert(!strcmp(ce_document_text(a->doc),"intro\n标题\ntail") && a->edit->cursor==6);
    expect_block(a,6,CE_BLOCK_HEADING,2);
    assert(ce_document_style_at(a->doc,6).marks&CE_MARK_ITALIC);
    const char *literal[]={"#######"," ##","x#"};
    for(size_t i=0;i<SDL_arraysize(literal);++i) {
        reset_writing(a,literal[i],CE_FORMAT_TEXT); a->edit->cursor=(int)strlen(literal[i]);
        writing_input(a," "); expect_block(a,0,CE_BLOCK_PARAGRAPH,0);
        assert(ce_document_length(a->doc)==strlen(literal[i])+1);
    }
    reset_writing(a,"",CE_FORMAT_TEXT); writing_input(a,"## pasted");
    expect_block(a,0,CE_BLOCK_PARAGRAPH,0); assert(!strcmp(ce_document_text(a->doc),"## pasted"));
    reset_writing(a,"<ul><li><p>##</p></li></ul>",CE_FORMAT_HTML);
    a->edit->cursor=2; writing_input(a," "); expect_block(a,0,CE_BLOCK_BULLET,0);
    assert(!strcmp(ce_document_text(a->doc),"## "));
    reset_writing(a,"##",CE_FORMAT_TEXT); a->edit->highlight1=0; a->edit->highlight2=a->edit->cursor=2;
    writing_input(a," "); expect_block(a,0,CE_BLOCK_PARAGRAPH,0);
    assert(!strcmp(ce_document_text(a->doc)," "));
    reset_writing(a,"##",CE_FORMAT_TEXT); a->edit->cursor=2;
    SDL_Event ime; SDL_zero(ime); ime.type=SDL_EVENT_TEXT_EDITING; ime.edit.text="拼音"; ime.edit.length=2;
    assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE);
    writing_key(a,SDLK_1,SDL_KMOD_CTRL|SDL_KMOD_ALT);
    expect_block(a,0,CE_BLOCK_PARAGRAPH,0);
    writing_input(a," "); expect_block(a,0,CE_BLOCK_PARAGRAPH,0);
    assert(!strcmp(ce_document_text(a->doc),"## "));
}
static void test_list_toggle(App *a) {
    reset_writing(a,"<ul><li><p><strong>A</strong></p></li><li><p>B</p></li></ul>",CE_FORMAT_HTML);
    char *before=ce_document_export_json(a->doc); assert(before);
    action(a,ACT_BULLETS); expect_block(a,0,CE_BLOCK_PARAGRAPH,0); expect_block(a,2,CE_BLOCK_BULLET,0);
    assert(ce_document_style_at(a->doc,0).marks&CE_MARK_BOLD);
    action(a,ACT_UNDO); expect_snapshot(a,before); free(before);
    a->edit->highlight1=0; a->edit->highlight2=a->edit->cursor=3;
    action(a,ACT_BULLETS); expect_block(a,0,CE_BLOCK_PARAGRAPH,0); expect_block(a,2,CE_BLOCK_PARAGRAPH,0);
    assert(a->edit->highlight1==0 && a->edit->highlight2==3);
    action(a,ACT_NUMBERS); expect_block(a,0,CE_BLOCK_ORDERED,0); expect_block(a,2,CE_BLOCK_ORDERED,0);
    action(a,ACT_NUMBERS); expect_block(a,0,CE_BLOCK_PARAGRAPH,0); expect_block(a,2,CE_BLOCK_PARAGRAPH,0);
    reset_writing(a,"<ol><li><p>A</p></li><li><p>B</p></li></ol>",CE_FORMAT_HTML);
    action(a,ACT_BULLETS); expect_block(a,0,CE_BLOCK_BULLET,0); expect_block(a,2,CE_BLOCK_BULLET,0);
    reset_writing(a,"<p>A</p><ul><li><p>B</p></li></ul>",CE_FORMAT_HTML);
    a->edit->highlight1=0; a->edit->highlight2=a->edit->cursor=3;
    action(a,ACT_BULLETS); expect_block(a,0,CE_BLOCK_BULLET,0); expect_block(a,2,CE_BLOCK_BULLET,0);
}
static void *reject_json_allocation(size_t size) { (void)size; return NULL; }
static void test_failed_alignment_preserves_document(App *a) {
    reset_writing(a,"abc\nxyz",CE_FORMAT_TEXT);
    a->edit->highlight1=6; a->edit->highlight2=a->edit->cursor=1;
    char *before=ce_document_export_json(a->doc); assert(before);
    uint64_t revision=ce_document_revision(a->doc);
    cJSON_Hooks hooks={reject_json_allocation,free}; cJSON_InitHooks(&hooks);
    writing_key(a,SDLK_J,SDL_KMOD_GUI|SDL_KMOD_SHIFT);
    cJSON_InitHooks(NULL);
    expect_snapshot(a,before); assert(ce_document_revision(a->doc)==revision);
    assert(a->edit->highlight1==6 && a->edit->highlight2==1 && a->edit->cursor==1);
    assert(!strcmp(a->edit->text->text,"abc\nxyz") && *a->edit_error && !strcmp(a->status,a->edit_error));
    assert(!ce_document_can_undo(a->doc) && !ce_document_is_modified(a->doc));
    free(before);
}
static void test_failed_heading_preserves_document(App *a) {
    reset_writing(a,"##",CE_FORMAT_TEXT); a->edit->cursor=2;
    char *before=ce_document_export_json(a->doc); assert(before);
    cJSON_Hooks hooks={reject_json_allocation,free}; cJSON_InitHooks(&hooks);
    writing_input(a," ");
    cJSON_InitHooks(NULL);
    expect_snapshot(a,before); assert(a->edit->cursor==2 && !strcmp(a->edit->text->text,"##"));
    assert(!ce_document_can_undo(a->doc) && !ce_document_is_modified(a->doc));
    free(before);
}
static void test_writing_mark_keys(App *a) {
    const struct { SDL_Keycode key; SDL_Keymod mods; CeMark mark; Action action; const char *label; } keys[]={
        {SDLK_GRAVE,0,CE_MARK_CODE,ACT_CODE,"代码"}, {SDLK_X,SDL_KMOD_SHIFT,CE_MARK_STRIKE,ACT_STRIKE,"删除线"},
        {SDLK_M,SDL_KMOD_ALT,CE_MARK_COMMENT,ACT_COMMENT,"注释"}, {SDLK_N,SDL_KMOD_ALT,CE_MARK_FOOTNOTE,ACT_FOOTNOTE,"脚注"}
    };
    for (size_t i=0;i<SDL_arraysize(keys);++i) {
        bool toolbar=false;
        for (size_t j=0;j<SDL_arraysize(tool_text_commands);++j)
            if (tool_text_commands[j].action==keys[i].action && strstr(tool_text_commands[j].name,keys[i].label)) toolbar=true;
        assert(toolbar);
        for (int mac=0;mac<=1;mac++) {
            reset_writing(a,"<p><strong>body</strong></p>",CE_FORMAT_HTML);
            a->edit->highlight1=3; a->edit->highlight2=a->edit->cursor=1;
            SDL_Keymod mod=keys[i].mods|(mac?SDL_KMOD_LGUI:SDL_KMOD_RCTRL);
            EditBox_SetFocus(a->edit,false); writing_key(a,keys[i].key,mod);
            EditBox_SetFocus(a->edit,true);
            char *active=a->active; a->active=NULL; writing_key(a,keys[i].key,mod); a->active=active;
            writing_key(a,keys[i].key,mod|SDL_KMOD_ALT|SDL_KMOD_SHIFT);
            SDL_Event ime; SDL_zero(ime); ime.type=SDL_EVENT_TEXT_EDITING; ime.edit.text="字"; ime.edit.length=1;
            assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && a->edit->composition_snapshot);
            writing_key(a,keys[i].key,mod);
            assert(a->edit->composition_snapshot && EditBox_CancelComposition(a->edit));
            assert(a->prompt_mode==PROMPT_NONE && !a->manager_open && !ce_document_can_undo(a->doc));
            writing_key(a,keys[i].key,mod);
            if(keys[i].mark==CE_MARK_FOOTNOTE) {
                assert(a->prompt_mode==PROMPT_FOOTNOTE);
                EditBox_SetText(a->prompt,"first"); writing_key(a,SDLK_RETURN,0);
                assert(a->prompt_mode==PROMPT_NONE && !strcmp(ce_document_style_at(a->doc,1).footnote,"first"));
            }
            assert(ce_document_style_at(a->doc,1).marks==(CE_MARK_BOLD|keys[i].mark));
            assert(ce_document_style_at(a->doc,0).marks==CE_MARK_BOLD && ce_document_style_at(a->doc,3).marks==CE_MARK_BOLD);
            action(a,ACT_UNDO); assert(ce_document_style_at(a->doc,1).marks==CE_MARK_BOLD);
            action(a,ACT_REDO); assert(ce_document_style_at(a->doc,1).marks==(CE_MARK_BOLD|keys[i].mark));
        }
    }
}
static void test_footnote_prompt(App *a) {
    reset_writing(a,"<p>x<span data-notelab-footnote=\"old\">a<em>b</em>c</span>z</p>",CE_FORMAT_HTML);
    a->edit->cursor=2;
    writing_key(a,SDLK_N,SDL_KMOD_GUI|SDL_KMOD_ALT);
    assert(a->prompt_mode==PROMPT_FOOTNOTE && !strcmp(a->prompt->text->text,"old"));
    assert(a->selection_start==1 && a->selection_end==4);
    EditBox_SetText(a->prompt,"新 & note"); writing_key(a,SDLK_RETURN,0);
    assert(!strcmp(ce_document_style_at(a->doc,1).footnote,"新 & note"));
    assert(!strcmp(ce_document_style_at(a->doc,3).footnote,"新 & note"));
    a->edit->highlight1=4; a->edit->highlight2=a->edit->cursor=1;
    action(a,ACT_FOOTNOTE); assert(!strcmp(a->prompt->text->text,"新 & note"));
    char oversized[CE_FOOTNOTE_MAX_BYTES+2]; memset(oversized,'x',sizeof oversized-1); oversized[sizeof oversized-1]=0;
    EditBox_SetText(a->prompt,oversized); writing_key(a,SDLK_RETURN,0);
    assert(a->prompt_mode==PROMPT_FOOTNOTE && !strcmp(ce_document_style_at(a->doc,1).footnote,"新 & note"));
    EditBox_SetText(a->prompt,""); writing_key(a,SDLK_RETURN,0);
    assert(ce_document_style_at(a->doc,2).marks==CE_MARK_ITALIC && !ce_document_style_at(a->doc,1).marks);
    action(a,ACT_UNDO); assert(!strcmp(ce_document_style_at(a->doc,2).footnote,"新 & note"));
    reset_writing(a,"",CE_FORMAT_TEXT);
    action(a,ACT_FOOTNOTE); EditBox_SetText(a->prompt,"pending"); writing_key(a,SDLK_RETURN,0);
    action(a,ACT_FOOTNOTE); assert(!strcmp(a->prompt->text->text,"pending")); close_prompt(a);
    action(a,ACT_CODE); action(a,ACT_STRIKE); action(a,ACT_COMMENT);
    writing_input(a,"a"); CeStyle st=ce_document_style_at(a->doc,0);
    assert(st.marks==(CE_MARK_FOOTNOTE|CE_MARK_CODE|CE_MARK_STRIKE|CE_MARK_COMMENT) && !strcmp(st.footnote,"pending"));
    action(a,ACT_CLEAR); writing_input(a,"b");
    assert(!a->typing_footnote && !ce_document_style_at(a->doc,1).marks);
}
static void test_inline_markdown(App *a) {
    const struct { const char *delimiter; CeMark mark; } rules[]={
        {"**",CE_MARK_BOLD},{"*",CE_MARK_ITALIC},{"`",CE_MARK_CODE},{"~~",CE_MARK_STRIKE},{"%%",CE_MARK_COMMENT}
    };
    assert(a->inline_markdown_enabled);
    for (size_t i=0;i<SDL_arraysize(rules);++i) {
        reset_writing(a,"prefix  tail",CE_FORMAT_TEXT); a->edit->cursor=7;
        char key[]={rules[i].delimiter[0],0}, raw[64];
        size_t n=strlen(rules[i].delimiter);
        for (size_t j=0;j<n;j++) writing_input(a,key);
        writing_input(a,"字"); writing_input(a,"🙂");
        for (size_t j=0;j<n;j++) writing_input(a,key);
        assert(!strcmp(ce_document_text(a->doc),"prefix 字🙂 tail") && a->edit->cursor==14);
        assert(ce_document_style_at(a->doc,7).marks==rules[i].mark && ce_document_style_at(a->doc,10).marks==rules[i].mark);
        assert(!ce_document_style_at(a->doc,6).marks && !ce_document_style_at(a->doc,14).marks);
        writing_input(a,"!"); assert(!ce_document_style_at(a->doc,14).marks);
        action(a,ACT_UNDO); assert(!strcmp(ce_document_text(a->doc),"prefix 字🙂 tail"));
        action(a,ACT_UNDO);
        snprintf(raw,sizeof raw,"prefix %s字🙂%s tail",rules[i].delimiter,rules[i].delimiter);
        assert(!strcmp(ce_document_text(a->doc),raw) && !ce_document_style_at(a->doc,7+n).marks);
        action(a,ACT_REDO); assert(ce_document_style_at(a->doc,7).marks==rules[i].mark);
    }
    reset_writing(a,"<p>~~<em>a</em>b~</p>",CE_FORMAT_HTML); a->edit->cursor=5; writing_input(a,"~");
    assert(!strcmp(ce_document_text(a->doc),"ab") && ce_document_style_at(a->doc,0).marks==(CE_MARK_ITALIC|CE_MARK_STRIKE));
    action(a,ACT_UNDO); assert(!strcmp(ce_document_text(a->doc),"~~ab~~") && ce_document_style_at(a->doc,2).marks==CE_MARK_ITALIC);
    reset_writing(a,"",CE_FORMAT_TEXT); writing_input(a,"**chunk**");
    assert(!strcmp(ce_document_text(a->doc),"chunk") && ce_document_style_at(a->doc,0).marks==CE_MARK_BOLD);
    action(a,ACT_UNDO); assert(!strcmp(ce_document_text(a->doc),"**chunk**"));
}
static void test_inline_exclusions(App *a) {
    const char *literal[]={"****","**","``","~~~~","%%%%","**word*","*a\nb*"};
    for (size_t i=0;i<SDL_arraysize(literal);i++) {
        reset_writing(a,"",CE_FORMAT_TEXT); writing_input(a,literal[i]);
        assert(!strcmp(ce_document_text(a->doc),literal[i]) && !ce_document_style_at(a->doc,0).marks);
    }
    reset_writing(a,"",CE_FORMAT_TEXT); a->inline_markdown_enabled=false;
    writing_input(a,"%%literal%%"); assert(!strcmp(ce_document_text(a->doc),"%%literal%%"));
    a->inline_markdown_enabled=true;
    reset_writing(a,"<pre><code>**x*</code></pre>",CE_FORMAT_HTML); a->edit->cursor=4;
    writing_input(a,"*"); assert(!strcmp(ce_document_text(a->doc),"**x**") && !ce_document_style_at(a->doc,2).marks);
    reset_writing(a,"**x*",CE_FORMAT_TEXT); a->edit->cursor=4;
    SDL_Event ime; SDL_zero(ime); ime.type=SDL_EVENT_TEXT_EDITING; ime.edit.text="*"; ime.edit.length=1;
    assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && a->edit->composition_snapshot);
    assert(!strcmp(ce_document_text(a->doc),"**x*")); writing_input(a,"*");
    assert(!strcmp(ce_document_text(a->doc),"**x**") && !ce_document_style_at(a->doc,2).marks);
    reset_writing(a,"",CE_FORMAT_TEXT);
    PlatformWebClipboardData data={.plain="%%pasted%%"};
    assert(browser_clipboard_paste(&data,a));
    assert(!strcmp(ce_document_text(a->doc),"%%pasted%%") && !ce_document_style_at(a->doc,2).marks);
}
static void test_failed_inline_input(App *a) {
    reset_writing(a,"prefix **x* tail",CE_FORMAT_TEXT); a->edit->cursor=11;
    char *before=ce_document_export_json(a->doc); assert(before);
    uint64_t revision=ce_document_revision(a->doc);
    cJSON_Hooks hooks={reject_json_allocation,free}; cJSON_InitHooks(&hooks);
    writing_input(a,"*");
    cJSON_InitHooks(NULL);
    expect_snapshot(a,before); free(before);
    assert(!strcmp(a->edit->text->text,"prefix **x* tail") && a->edit->cursor==11);
    assert(revision==ce_document_revision(a->doc) && !ce_document_can_undo(a->doc));
}
static void test_smart_typography(App *a) {
    const struct { const char *key,*literal,*glyph; } rules[]={{"-","--","—"},{".","...","…"}};
    assert(a->prefs.smart_typography);
    for(size_t i=0;i<SDL_arraysize(rules);i++) {
        reset_writing(a,"<p>字<strong>tail</strong></p>",CE_FORMAT_HTML);
        a->edit->cursor=(int)strlen("字");
        for(size_t j=0;j<strlen(rules[i].literal);j++) writing_input(a,rules[i].key);
        char converted[64],literal[64];
        snprintf(converted,sizeof converted,"字%stail",rules[i].glyph);
        snprintf(literal,sizeof literal,"字%stail",rules[i].literal);
        assert(!strcmp(ce_document_text(a->doc),converted) && !strcmp(a->edit->text->text,converted));
        assert(a->edit->cursor==(int)strlen("字")+(int)strlen(rules[i].glyph));
        assert(ce_document_style_at(a->doc,(size_t)a->edit->cursor).marks==CE_MARK_BOLD);
        writing_input(a,"x"); action(a,ACT_UNDO);
        assert(!strcmp(ce_document_text(a->doc),converted));
        action(a,ACT_UNDO); assert(!strcmp(ce_document_text(a->doc),literal));
        action(a,ACT_REDO); assert(!strcmp(ce_document_text(a->doc),converted));
    }
    reset_writing(a,"<p><code>x</code><strong>-</strong></p>",CE_FORMAT_HTML);
    a->inline_markdown_enabled=false; a->edit->cursor=2; writing_input(a,"-");
    assert(!strcmp(ce_document_text(a->doc),"x—") && ce_document_style_at(a->doc,1).marks==CE_MARK_BOLD);
    action(a,ACT_UNDO); assert(!strcmp(ce_document_text(a->doc),"x--") && ce_document_style_at(a->doc,2).marks==CE_MARK_BOLD);
    a->inline_markdown_enabled=true;

    reset_writing(a,"…",CE_FORMAT_TEXT); EditBox_SelectAll(a->edit); writing_input(a,"...");
    assert(!strcmp(ce_document_text(a->doc),"…") && a->edit->cursor==3 && a->edit->highlight1<0);
    action(a,ACT_UNDO); assert(!strcmp(ce_document_text(a->doc),"..."));

    reset_writing(a,"prior paragraph\n",CE_FORMAT_TEXT);
    a->edit->cursor=(int)ce_document_length(a->doc);
    for(int i=0;i<3;i++) writing_input(a,"-");
    assert(!strcmp(ce_document_text(a->doc),"prior paragraph\n---"));
    writing_key(a,SDLK_RETURN,0); expect_block(a,strlen("prior paragraph\n"),CE_BLOCK_RULE,0);
    action(a,ACT_UNDO); assert(!strcmp(ce_document_text(a->doc),"prior paragraph\n---"));
}
static void test_smart_typography_exclusions(App *a) {
    reset_writing(a,"x-",CE_FORMAT_TEXT); a->edit->cursor=2;
    PlatformWebClipboardData paste={.plain="-"};
    assert(browser_clipboard_paste(&paste,a) && !strcmp(ce_document_text(a->doc),"x--"));
    paste.plain="..."; assert(browser_clipboard_paste(&paste,a) && !strcmp(ce_document_text(a->doc),"x--..."));

    reset_writing(a,"x..",CE_FORMAT_TEXT); a->edit->cursor=3;
    SDL_Event ime; SDL_zero(ime); ime.type=SDL_EVENT_TEXT_EDITING; ime.edit.text="."; ime.edit.length=1;
    assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && a->edit->composition_snapshot);
    assert(!strcmp(ce_document_text(a->doc),"x..") && !ce_document_can_undo(a->doc));
    writing_input(a,"."); assert(!strcmp(ce_document_text(a->doc),"x..."));

    for(int fresh_key=0;fresh_key<=1;fresh_key++) {
        reset_writing(a,"x-",CE_FORMAT_TEXT); a->edit->cursor=2;
        ime.edit.text="候"; ime.edit.length=1;
        assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && a->edit->composition_snapshot);
        ime.edit.text=""; ime.edit.length=0;
        assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && !a->edit->composition_snapshot);
        if(fresh_key) writing_key(a,SDLK_MINUS,0);
        writing_input(a,"-"); assert(!strcmp(ce_document_text(a->doc),fresh_key?"x—":"x--"));
    }

    const char *code[]={"<pre><code>x</code></pre>","<p><code>x</code></p>"};
    for(size_t i=0;i<SDL_arraysize(code);i++) {
        reset_writing(a,code[i],CE_FORMAT_HTML); a->edit->cursor=1;
        writing_input(a,"-"); writing_input(a,"-");
        writing_input(a,"."); writing_input(a,"."); writing_input(a,".");
        assert(!strcmp(ce_document_text(a->doc),"x--..."));
    }
    /* Both an already-marked prefix and a just-enabled typing mark protect the run. */
    reset_writing(a,"<p><code>x.</code>.</p>",CE_FORMAT_HTML);
    a->edit->cursor=3; writing_input(a,"."); assert(!strcmp(ce_document_text(a->doc),"x..."));
    reset_writing(a,"x-",CE_FORMAT_TEXT); a->edit->cursor=2; action(a,ACT_CODE);
    writing_input(a,"-"); assert(!strcmp(ce_document_text(a->doc),"x--") && ce_document_style_at(a->doc,2).marks==CE_MARK_CODE);

    reset_writing(a,"x",CE_FORMAT_TEXT); a->edit->cursor=1; a->prefs.smart_typography=false;
    writing_input(a,"-"); writing_input(a,"-"); writing_input(a,"."); writing_input(a,"."); writing_input(a,".");
    assert(!strcmp(ce_document_text(a->doc),"x--..."));
    a->prefs.smart_typography=true;
}
static void test_failed_smart_input(App *a) {
    reset_writing(a,"x- tail",CE_FORMAT_TEXT); a->edit->cursor=2;
    uint64_t revision=ce_document_revision(a->doc);
    char *before=ce_document_export_json(a->doc); assert(before);
    reject_view_text="x— tail"; writing_input(a,"-");
    assert(!reject_view_text && ce_document_revision(a->doc)==revision && !ce_document_can_undo(a->doc));
    expect_snapshot(a,before); free(before);
    assert(!strcmp(a->edit->text->text,"x- tail") && a->edit->cursor==2 && !ce_document_is_modified(a->doc));
}
static void expect_focus_pixels(App *a,CeFocusScope scope,const size_t *offsets,const bool *dimmed,size_t count) {
    CeWritingPrefs prefs=a->prefs; prefs.focus_scope=scope;
    writing_apply_prefs(a,prefs,a->writing_fonts);
    assert(SDL_SetRenderLogicalPresentation(a->renderer,0,0,SDL_LOGICAL_PRESENTATION_DISABLED));
    assert(SDL_SetRenderViewport(a->renderer,NULL));
    SDL_SetRenderDrawColor(a->renderer,0,0,0,255); assert(SDL_RenderClear(a->renderer));
    EditBox_Draw(a->edit);
    SDL_Surface *pixels=SDL_RenderReadPixels(a->renderer,NULL); assert(pixels);
    for(size_t i=0;i<count;i++) {
        SDL_FRect glyph;
        if(a->rich_valid) assert(ce_rich_layout_caret(a->rich,offsets[i],&glyph));
        else {
            TTF_SubString sub; assert(TTF_GetTextSubString(a->edit->text,(int)offsets[i],&sub));
            SDL_RectToFRect(&sub.rect,&glyph);
        }
        Uint8 r,g,b,alpha;
        int x=(int)(a->edit->rect.x+glyph.x+1),y=(int)(a->edit->rect.y+glyph.y+glyph.h/2);
        assert(SDL_ReadSurfacePixel(pixels,x,y,&r,&g,&b,&alpha));
        if((r>120)!=dimmed[i]) fprintf(stderr,"focus %d, byte %zu, pixel %d,%d: %u\n",(int)scope,offsets[i],x,y,(unsigned)r);
        assert((r>120)==dimmed[i]);
    }
    SDL_DestroySurface(pixels);
}
static void test_focus_rendering(App *a) {
    SDL_Texture *target=SDL_CreateTexture(a->renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,400,320);
    assert(target && SDL_SetRenderTarget(a->renderer,target));
    const char *pages[]={"Above\nOld. Live words？！）」 Tail.\nBelow","Above\nOld. مرحبا？！）」 Tail.\nBelow"};
    for(size_t i=0;i<SDL_arraysize(pages);i++) {
        const char *page=pages[i];
        reset_writing(a,page,CE_FORMAT_TEXT); EditBox_SetFocus(a->edit,false);
        assert(TTF_SetTextColor(a->edit->text,0,0,0,255));
        const char *tokens[]={"Above","Old.",i?"مرحبا":"Live","」","Tail.","Below"};
        size_t offsets[SDL_arraysize(tokens)];
        for(size_t j=0;j<SDL_arraysize(tokens);j++) offsets[j]=(size_t)(strstr(page,tokens[j])-page);
        a->edit->cursor=(int)offsets[2];
        const bool off[]={false,false,false,false,false,false},paragraph[]={true,false,false,false,false,true};
        const bool sentence[]={true,true,false,false,true,true};
        for(int width=320;width>=120;width-=200) {
            a->edit->rect=a->editor_area=(SDL_FRect){4,4,(float)width,300};
            assert(TTF_SetTextWrapWidth(a->edit->text,width));
            expect_focus_pixels(a,CE_FOCUS_SCOPE_OFF,offsets,off,SDL_arraysize(offsets));
            assert(a->rich_valid==(i==0));
            expect_focus_pixels(a,CE_FOCUS_SCOPE_PARAGRAPH,offsets,paragraph,SDL_arraysize(offsets));
            expect_focus_pixels(a,CE_FOCUS_SCOPE_SENTENCE,offsets,sentence,SDL_arraysize(offsets));
        }
    }
    reset_writing(a,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ",CE_FORMAT_TEXT);
    EditBox_SetFocus(a->edit,false);
    a->edit->rect=a->editor_area=(SDL_FRect){4,4,90,300};
    assert(rich_prepare(a,a->edit)); SDL_FRect first; assert(ce_rich_layout_row_rect(a->rich,0,false,&first));
    size_t wrap=ce_rich_layout_hit_test(a->rich,1000,first.y+first.h/2);
    size_t positions[]={wrap-1,wrap,ce_document_length(a->doc)-1};
    const bool leading[]={true,false,true},trailing[]={false,true,true};
    a->edit->cursor=(int)wrap; a->edit->cursor_trailing=false;
    expect_focus_pixels(a,CE_FOCUS_SCOPE_LINE,positions,leading,SDL_arraysize(positions));
    a->edit->cursor_trailing=true;
    expect_focus_pixels(a,CE_FOCUS_SCOPE_LINE,positions,trailing,SDL_arraysize(positions));
    assert(SDL_SetRenderTarget(a->renderer,NULL)); SDL_DestroyTexture(target);
    CeWritingPrefs prefs=a->prefs; prefs.focus_scope=CE_FOCUS_SCOPE_OFF;
    writing_apply_prefs(a,prefs,a->writing_fonts); layout(a);
}
static void test_longform_input(App *a) {
    const char *markers[]={"-","*","+",">","23.","4)","0."};
    for(size_t i=0;i<SDL_arraysize(markers);i++) {
        reset_writing(a,markers[i],CE_FORMAT_TEXT); a->edit->cursor=(int)strlen(markers[i]);
        char *before=ce_document_export_json(a->doc); assert(before);
        writing_input(a," "); expect_block(a,0,i<3?CE_BLOCK_BULLET:i==3?CE_BLOCK_QUOTE:CE_BLOCK_ORDERED,0);
        assert(!*ce_document_text(a->doc)); action(a,ACT_UNDO); expect_snapshot(a,before); free(before);
    }
    reset_writing(a,"-",CE_FORMAT_TEXT); a->edit->cursor=1; writing_input(a," "); writing_input(a,"A");
    writing_key(a,SDLK_RETURN,0); expect_block(a,2,CE_BLOCK_BULLET,0);
    writing_key(a,SDLK_RETURN,0); expect_block(a,2,CE_BLOCK_PARAGRAPH,0);
    reset_writing(a,"<p></p><p><a href=\"https://example.com\">Reference link</a></p>",CE_FORMAT_HTML);
    writing_input(a,"-"); writing_input(a," "); writing_input(a,"First item"); writing_key(a,SDLK_RETURN,0);
    writing_input(a,"Second item"); writing_key(a,SDLK_RETURN,0); writing_key(a,SDLK_RETURN,0);
    assert(a->edit->cursor==23); expect_block(a,23,CE_BLOCK_PARAGRAPH,0);
    writing_input(a,"```js"); writing_key(a,SDLK_RETURN,0); expect_block(a,23,CE_BLOCK_CODE,0);
    writing_input(a,"code"); assert(!strcmp(ce_document_text(a->doc),"First item\nSecond item\ncode\nReference link"));
    assert(!(ce_document_style_at(a->doc,23).marks&CE_MARK_LINK));
    assert(ce_document_style_at(a->doc,28).marks&CE_MARK_LINK);
    reset_writing(a,">",CE_FORMAT_TEXT); a->edit->cursor=1; writing_input(a," "); writing_input(a,"quote");
    writing_key(a,SDLK_RETURN,0); expect_block(a,6,CE_BLOCK_QUOTE,0);
    writing_key(a,SDLK_RETURN,0); expect_block(a,6,CE_BLOCK_PARAGRAPH,0);
    reset_writing(a,"```c",CE_FORMAT_TEXT); a->edit->cursor=4; writing_key(a,SDLK_RETURN,0);
    expect_block(a,0,CE_BLOCK_CODE,0); writing_input(a,"x"); writing_key(a,SDLK_RETURN,0); writing_input(a,"y");
    assert(!strcmp(ce_document_text(a->doc),"x\ny") && ce_document_block_count(a->doc)==1);
    writing_key(a,SDLK_RETURN,SDL_KMOD_CTRL); expect_block(a,4,CE_BLOCK_PARAGRAPH,0);
    reset_writing(a,"```",CE_FORMAT_TEXT); a->edit->cursor=3; writing_key(a,SDLK_RETURN,0);
    writing_input(a,"code"); writing_key(a,SDLK_RETURN,0); writing_input(a,"```");
    char *fenced=ce_document_export_json(a->doc); assert(fenced);
    writing_key(a,SDLK_RETURN,0); assert(!strcmp(ce_document_text(a->doc),"code\n"));
    expect_block(a,5,CE_BLOCK_PARAGRAPH,0); action(a,ACT_UNDO); expect_snapshot(a,fenced); free(fenced);
    reset_writing(a,"---",CE_FORMAT_TEXT); a->edit->cursor=3; char *before=ce_document_export_json(a->doc);
    writing_key(a,SDLK_RETURN,0); expect_block(a,0,CE_BLOCK_RULE,0); expect_block(a,4,CE_BLOCK_PARAGRAPH,0);
    assert(a->edit->cursor==4); action(a,ACT_UNDO); expect_snapshot(a,before); free(before);
    reset_writing(a,"",CE_FORMAT_TEXT); writing_input(a,"- pasted"); expect_block(a,0,CE_BLOCK_PARAGRAPH,0);
}
#include "line_marker_checks.inc"
#include "sentence_focus_checks.inc"
#include "select_sentence_checks.inc"
#include "writing_layout_controls_checks.inc"
static void test_tables(App *a) {
    reset_writing(a,"beforeafter",CE_FORMAT_TEXT);
    a->edit->cursor=6;
    const char *with_table="before\n\xef\xbf\xbc\nafter";
    reject_view_text=with_table;
    action(a,ACT_TABLE);
    assert(!reject_view_text && !ce_document_can_undo(a->doc) && !strcmp(ce_document_text(a->doc),"beforeafter"));
    action(a,ACT_TABLE);
    assert(!strcmp(ce_document_text(a->doc),with_table) && a->edit->cursor==7);
    expect_block(a,7,CE_BLOCK_TABLE,0);
    char *starter=ce_document_export_json(a->doc); assert(starter);
    action(a,ACT_TABLE);
    assert(a->prompt_mode==PROMPT_TABLE && strstr(a->prompt->text->text,"| --- | --- |"));
    assert(EditBox_SetText(a->prompt,"invalid"));
    writing_key(a,SDLK_RETURN,SDL_KMOD_CTRL);
    assert(a->prompt_mode==PROMPT_TABLE); expect_snapshot(a,starter);
    assert(EditBox_SetText(a->prompt,"| A | B | C |\n| :--- | :---: | ---: |\n| 1 | **two** | 3 |\n| x | y | z |"));
    writing_key(a,SDLK_RETURN,SDL_KMOD_CTRL);
    assert(a->prompt_mode==PROMPT_NONE && !strcmp(ce_document_text(a->doc),with_table));
    char *updated=ce_document_table_source(a->doc,1);
    assert(updated && strstr(updated,"**two**") && strstr(updated,"| x | y | z |"));
    action(a,ACT_TABLE); assert(!strcmp(a->prompt->text->text,updated));
    writing_key(a,SDLK_ESCAPE,0);
    action(a,ACT_UNDO); expect_snapshot(a,starter);
    action(a,ACT_UNDO);
    assert(!strcmp(ce_document_text(a->doc),"beforeafter") && !ce_document_can_undo(a->doc));
    free(starter); free(updated);
    reset_writing(a,"<table data-source=\"archive\"><tr><th>X</th><th>Y</th></tr>"
                    "<tr><td data-keep=\"1\"><span data-notelab-comment=\"1\">secret</span></td>"
                    "<td>old</td></tr></table>",CE_FORMAT_HTML);
    action(a,ACT_TABLE);
    assert(a->prompt_mode==PROMPT_TABLE && strstr(a->prompt->text->text,"secret"));
    char *changed=copy_string(a->prompt->text->text); assert(changed);
    char *word=strstr(changed,"old"); assert(word); memcpy(word,"new",3);
    assert(EditBox_SetText(a->prompt,changed)); free(changed);
    writing_key(a,SDLK_RETURN,SDL_KMOD_GUI);
    char *html=ce_document_export_html(a->doc);
    assert(html && strstr(html,"data-source=\"archive\"") && strstr(html,"data-keep=\"1\"") &&
           strstr(html,"data-notelab-comment=\"1\">secret") && strstr(html,">new<"));
    free(html);
}
static void test_tasks(App *a) {
    CeBlockInfo block;
    /* Direct [ ] / [x] / [X] + space conversion and 1-step Undo back to literal text. */
    const char *boxes[]={"[ ]","[x]","[X]"};
    for(size_t i=0;i<SDL_arraysize(boxes);i++) {
        reset_writing(a,boxes[i],CE_FORMAT_TEXT); a->edit->cursor=3;
        char *before=ce_document_export_json(a->doc); assert(before);
        writing_input(a," ");
        assert(ce_document_block_at(a->doc,0,&block) && block.kind==CE_BLOCK_TASK && block.checked==(i>0));
        assert(!*ce_document_text(a->doc));
        action(a,ACT_UNDO); expect_snapshot(a,before); free(before);
    }
    /* Typing "- [ ] " char-by-char converts via typed_dash and Undos back to "- [ ]". */
    reset_writing(a,"",CE_FORMAT_TEXT);
    writing_input(a,"-"); writing_input(a," ");
    expect_block(a,0,CE_BLOCK_BULLET,0);
    writing_input(a,"["); writing_input(a," "); writing_input(a,"]"); writing_input(a," ");
    assert(ce_document_block_at(a->doc,0,&block) && block.kind==CE_BLOCK_TASK && !block.checked);
    assert(!*ce_document_text(a->doc));
    action(a,ACT_UNDO);
    expect_block(a,0,CE_BLOCK_PARAGRAPH,0);
    assert(!strcmp(ce_document_text(a->doc),"- [ ]"));
    /* Enter continues an unchecked task; second Enter exits to paragraph. */
    reset_writing(a,"",CE_FORMAT_TEXT);
    writing_input(a,"["); writing_input(a,"x"); writing_input(a,"]"); writing_input(a," ");
    writing_input(a,"Done"); writing_key(a,SDLK_RETURN,0);
    assert(ce_document_block_at(a->doc,5,&block) && block.kind==CE_BLOCK_TASK && !block.checked);
    writing_key(a,SDLK_RETURN,0);
    expect_block(a,5,CE_BLOCK_PARAGRAPH,0);
    /* Ctrl/Cmd+Alt+X toggles paragraph -> task -> checked -> unchecked and respects IME guard. */
    reset_writing(a,"Item",CE_FORMAT_TEXT); a->edit->cursor=2;
    writing_key(a,SDLK_X,SDL_KMOD_CTRL|SDL_KMOD_ALT);
    assert(ce_document_block_at(a->doc,0,&block) && block.kind==CE_BLOCK_TASK && !block.checked);
    writing_key(a,SDLK_X,SDL_KMOD_GUI|SDL_KMOD_ALT);
    assert(ce_document_block_at(a->doc,0,&block) && block.kind==CE_BLOCK_TASK && block.checked);
    writing_key(a,SDLK_X,SDL_KMOD_CTRL|SDL_KMOD_ALT);
    assert(ce_document_block_at(a->doc,0,&block) && block.kind==CE_BLOCK_TASK && !block.checked);
    a->edit->composition_length=1;
    writing_key(a,SDLK_X,SDL_KMOD_CTRL|SDL_KMOD_ALT);
    assert(ce_document_block_at(a->doc,0,&block) && block.kind==CE_BLOCK_TASK && !block.checked);
    a->edit->composition_length=0;
}
int main(int argc,char **argv) {
    assert(argc>=3); void *state=NULL;
    /* Each invocation starts with fresh writing preferences and article positions. */
    char *notes=NULL;
    assert(SDL_asprintf(&notes,"%s/run-%llu",argv[1],(unsigned long long)SDL_GetPerformanceCounter())>=0);
    char *args[]={"writing-test","--notes",notes,"--font",argv[2]};
    assert(SDL_AppInit(&state,5,args)==SDL_APP_CONTINUE); App *a=state;
    free(a->active); a->active=copy_string("writing.json"); assert(a->active);
    test_heading_keys(a); test_markdown_headings(a); test_list_toggle(a);
    test_alignment_keys(a); test_alignment_guards(a); test_alignment_typing_boundary(a);
    test_failed_alignment_preserves_document(a);
    test_writing_mark_keys(a); test_footnote_prompt(a); test_inline_markdown(a);
    test_inline_exclusions(a); test_failed_inline_input(a);
    test_smart_typography(a); test_smart_typography_exclusions(a); test_failed_smart_input(a);
    test_focus_rendering(a);
    test_failed_heading_preserves_document(a); test_longform_input(a);
    test_tables(a); test_tasks(a);
    test_line_marker(a);
    test_sentence_focus(a);
    test_select_sentence(a);
    test_writing_layout_controls(a);
    SDL_AppQuit(a,SDL_APP_SUCCESS); SDL_free(notes); puts("application writing commands passed"); return 0;
}
