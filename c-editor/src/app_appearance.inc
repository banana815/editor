static bool appearance_font_size(App *a,float points) {
    float previous=TTF_GetFontSize(a->writing_emoji_font);
    if(!TTF_SetFontSize(a->writing_emoji_font,points)) return false;
    if(TTF_SetFontSize(a->writing_font,points)) return true;
    TTF_SetFontSize(a->writing_emoji_font,previous);
    return false;
}

static void appearance_open(App *a) {
    ce_appearance_open(&a->appearance,a->base_notes_root);
    const CeWritingAppearance *v=&a->appearance.value;
    if(v->font_points!=TTF_GetFontSize(a->writing_font) && !appearance_font_size(a,(float)v->font_points))
        SDL_Log("Cannot apply the saved writing font size: %s",SDL_GetError());
    a->typewriter=v->typewriter;
    a->typewriter_band=v->typewriter_band;
    a->paragraph_focus=v->paragraph_focus;
    a->dark=v->dark;
    a->line_marker=v->line_marker;
    a->rich_dirty=true;
}

static void appearance_save(App *a) {
    CeWritingAppearance v={
        .font_points=(int)TTF_GetFontSize(a->writing_font),.typewriter_band=a->typewriter_band,
        .typewriter=a->typewriter,.paragraph_focus=a->paragraph_focus,.dark=a->dark,.line_marker=a->line_marker
    };
    if(ce_appearance_equal(&v,&a->appearance.value)) return;
    if(ce_appearance_save(&a->appearance,&v)) platform_persist_preferences(true);
    else passive_message(a,"本次外观已应用，写作偏好未能保存");
}
