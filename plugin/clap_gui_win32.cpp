// CATAPULT CLAP GUI — Win32 adapter (window code lives in gui_win32.h).
#include <clap/all.h>
#include "gui_win32.h"

#include <cstring>

extern double egrinGuiReadParam(void* plug, uint32_t id);
extern void egrinGuiSetParam(void* plug, uint32_t id, double v);

namespace {

using namespace egrin_gui;

Win32GuiWindow* g_gui = nullptr;

bool guiIsApiSupported(const clap_plugin_t*, const char* api, bool isFloating) {
    return !isFloating && std::strcmp(api, CLAP_WINDOW_API_WIN32) == 0;
}
bool guiGetPreferredApi(const clap_plugin_t*, const char** api, bool* isFloating) {
    *api = CLAP_WINDOW_API_WIN32;
    *isFloating = false;
    return true;
}
bool guiCreate(const clap_plugin_t* plugin, const char*, bool) {
    if (g_gui) return true;
    auto* s = new Win32GuiWindow();
    s->ctl.plug = plugin->plugin_data;
    s->ctl.readParam = egrinGuiReadParam;
    s->ctl.writeParam = egrinGuiSetParam;
    g_gui = s;
    return true;
}
void guiDestroy(const clap_plugin_t*) {
    if (!g_gui) return;
    g_gui->destroy();
    delete g_gui;
    g_gui = nullptr;
}
bool guiSetScale(const clap_plugin_t*, double) { return true; }
bool guiGetSize(const clap_plugin_t*, uint32_t* w, uint32_t* h) {
    *w = kW; *h = kH;
    return true;
}
bool guiCanResize(const clap_plugin_t*) { return false; }
bool guiGetResizeHints(const clap_plugin_t*, clap_gui_resize_hints_t*) { return false; }
bool guiAdjustSize(const clap_plugin_t*, uint32_t* w, uint32_t* h) {
    *w = kW; *h = kH;
    return true;
}
bool guiSetSize(const clap_plugin_t*, uint32_t, uint32_t) { return true; }
bool guiSetParent(const clap_plugin_t*, const clap_window_t* window) {
    if (!g_gui) return false;
    return g_gui->attach(static_cast<HWND>(window->win32));
}
bool guiSetTransient(const clap_plugin_t*, const clap_window_t*) { return false; }
void guiSuggestTitle(const clap_plugin_t*, const char*) {}
bool guiShow(const clap_plugin_t*) {
    if (!g_gui) return false;
    g_gui->show();
    return true;
}
bool guiHide(const clap_plugin_t*) {
    if (!g_gui) return false;
    g_gui->hide();
    return true;
}

const clap_plugin_gui_t kGui = {
    guiIsApiSupported, guiGetPreferredApi, guiCreate, guiDestroy, guiSetScale,
    guiGetSize, guiCanResize, guiGetResizeHints, guiAdjustSize, guiSetSize,
    guiSetParent, guiSetTransient, guiSuggestTitle, guiShow, guiHide,
};

} // namespace

const clap_plugin_gui_t* egrinGuiExtension() { return &kGui; }
