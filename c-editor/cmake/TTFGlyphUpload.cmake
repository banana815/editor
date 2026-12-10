# Keep the verified SDL_ttf 3.2.2 checkout intact. Its stock renderer locks
# a glyph-sized rectangle, but GLES2 uploads the entire atlas at unlock.
# Compile the same renderer with a direct update of the rasterized glyph.
set(_atlas_source "${editor_sdl_ttf_SOURCE_DIR}/src/SDL_renderer_textengine.c")
set(_atlas_copy "${editor_sdl_ttf_BINARY_DIR}/notelab/SDL_renderer_textengine.c")
file(READ "${_atlas_source}" _atlas_original)
set(_glyph_update [=[    /* Note Lab modification: update only this glyph in the atlas. */
    if (!SDL_UpdateTexture(glyph->atlas->texture, &glyph->rect, surface->pixels, surface->pitch)) {
        return false;
    }
]=])
string(REGEX REPLACE
  "(static bool UpdateGlyph\\([^\n]+\\)\n\\{)\n.*\n(    glyph->image_type = image_type;)"
  "\\1\n${_glyph_update}\n\\2"
  _atlas_patched "${_atlas_original}")
if(_atlas_patched STREQUAL _atlas_original)
  message(FATAL_ERROR "Could not locate the pinned SDL_ttf glyph upload")
endif()
file(CONFIGURE OUTPUT "${_atlas_copy}" CONTENT "${_atlas_patched}" @ONLY)
get_target_property(_ttf_target SDL3_ttf::SDL3_ttf ALIASED_TARGET)
get_target_property(_ttf_sources ${_ttf_target} SOURCES)
list(TRANSFORM _ttf_sources REPLACE "^src/SDL_renderer_textengine[.]c$" "${_atlas_copy}")
set_property(TARGET ${_ttf_target} PROPERTY SOURCES "${_ttf_sources}")
set_source_files_properties("${_atlas_copy}" TARGET_DIRECTORY ${_ttf_target}
  PROPERTIES INCLUDE_DIRECTORIES "${editor_sdl_ttf_SOURCE_DIR}/src")
