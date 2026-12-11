// CATAPULT CLAP GUI — X11 adapter (window code lives in gui_x11.h).
#include <clap/all.h>
#include "gui_x11.h"

#include <cstring>

extern double egrinGuiReadParam(void* plug, uint32_t id);
extern void egrinGuiSetParam(void* plug, uint32_t id, double v);

namespace {

using namespace egrin_gui;

X11GuiWindow* g_gui = nullptr;

bool guiIsApiSupported(const clap_plugin_t*, const char* api, bool isFloating) {
    return !isFloating && std::strcmp(api, CLAP_WINDOW_API_X11) == 0;
}
bool guiGetPreferredApi(const clap_plugin_t*, const char** api, bool* isFloating) {
    *api = CLAP_WINDOW_API_X11;
    *isFloating = false;
    return true;
}
bool guiCreate(const clap_plugin_t* plugin, const char*, bool) {
    if (g_gui) return true;
    auto* s = new X11GuiWindow();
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
    return g_gui->attach(window->x11);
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

// Test helper: render the panel to a PNG without a display.
extern "C" bool egrin_snapshot_png(void* pluginData, const char* path) {
    egrin_gui::Controller ctl;
    ctl.plug = pluginData;
    ctl.readParam = egrinGuiReadParam;
    ctl.writeParam = egrinGuiSetParam;
    return egrin_gui::snapshotPng(ctl, path);
}
