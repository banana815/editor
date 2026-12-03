/* SDL_ttf shapes the plain-text fallback in its own font. Its line advance
 * can change without touching fonts used for rich text, CSL or preview. */
static void appearance_plain_spacing(App *a) {
    int natural=TTF_GetFontLineSkip(a->writing_font);
    float points=TTF_GetFontSize(a->writing_font);
    int change=a->line_spacing>0?(int)SDL_ceilf(points*.25f):
               a->line_spacing<0?-(int)SDL_ceilf(points*.10f):0;
    TTF_SetFontLineSkip(a->writing_plain_font,SDL_max(1,natural+change));
}

static bool appearance_font_size(App *a,float points) {
    TTF_Font *fonts[]={a->writing_font,a->writing_emoji_font,a->writing_plain_font};
    float previous=TTF_GetFontSize(a->writing_font);
    for(size_t i=0;i<SDL_arraysize(fonts);i++) {
        if(!TTF_SetFontSize(fonts[i],points)) {
            while(i) TTF_SetFontSize(fonts[--i],previous);
            appearance_plain_spacing(a);
            return false;
        }
    }
    appearance_plain_spacing(a);
    return true;
}

static void appearance_open(App *a) {
    ce_appearance_open(&a->appearance,a->base_notes_root);
    const CeWritingAppearance *v=&a->appearance.value;
    if(v->font_points!=TTF_GetFontSize(a->writing_font) && !appearance_font_size(a,(float)v->font_points))
        SDL_Log("Cannot apply the saved writing font size: %s",SDL_GetError());
    a->column_width=v->column_width;
    a->line_spacing=v->line_spacing;
    appearance_plain_spacing(a);
    a->typewriter=v->typewriter;
    a->typewriter_band=v->typewriter_band;
    a->paragraph_focus=v->paragraph_focus;
    a->sentence_focus=v->sentence_focus;
    a->sort_modified=v->sort_modified;
    a->dark=v->dark;
    a->line_marker=v->line_marker;
    a->rich_dirty=true;
}

static void appearance_save(App *a) {
    CeWritingAppearance v={
        .font_points=(int)TTF_GetFontSize(a->writing_font),.typewriter_band=a->typewriter_band,
        .column_width=a->column_width,.line_spacing=a->line_spacing,
        .typewriter=a->typewriter,.paragraph_focus=a->paragraph_focus,.sentence_focus=a->sentence_focus,.sort_modified=a->sort_modified,
        .dark=a->dark,.line_marker=a->line_marker
    };
    if(ce_appearance_equal(&v,&a->appearance.value)) return;
    if(ce_appearance_save(&a->appearance,&v)) platform_persist_preferences(true);
    else passive_message(a,"本次外观已应用，写作偏好未能保存");
}
