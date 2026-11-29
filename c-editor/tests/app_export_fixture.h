/* Use the production exporter and an isolated destination chosen by the test. */
static char export_path[2304];
static const char *export_name;
static void SDLCALL fixture_save_dialog(SDL_DialogFileCallback callback,void *context,SDL_Window *window,
                                          const SDL_DialogFileFilter *filters,int count,const char *name) {
    (void)window;
    assert(export_name && !strcmp(name,export_name) && count==1 && !strcmp(filters->pattern,strrchr(name,'.')+1));
    const char *paths[]={export_path,NULL}; callback(context,paths,0);
}
#define SDL_ShowSaveFileDialog fixture_save_dialog
#include "../src/platform_export.c"
#undef SDL_ShowSaveFileDialog
