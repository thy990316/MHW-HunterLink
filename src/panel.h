#ifndef CROSSHAIR_PANEL_H
#define CROSSHAIR_PANEL_H
#include <windows.h>
#include "core.h"
enum { SC_EVENT_MENU_OPEN=1, SC_EVENT_MENU_CLOSED, SC_EVENT_SAVED, SC_EVENT_IMAGE_ERROR, SC_EVENT_ENABLED, SC_EVENT_DISABLED };
enum { SC_PANEL_PREVIEW=100, SC_PANEL_STYLE, SC_PANEL_ENABLED, SC_PANEL_DOT,
    SC_PANEL_CHAT, SC_PANEL_MENU_CHAT, SC_PANEL_FOCUS, SC_PANEL_PLAYER,
    SC_PANEL_IMAGE=120, SC_PANEL_RELOAD, SC_PANEL_RESET, SC_PANEL_STATUS, SC_PANEL_HINT,
    SC_PANEL_SLIDER=200, SC_PANEL_VALUE=250, SC_PANEL_KEY=300 };
typedef struct {
    void (*read)(CrosshairSettings *out);
    void (*change)(const CrosshairSettings *settings);
    int (*save)(const CrosshairSettings *settings);
    void (*event)(int event);
    void (*reload)(void);
    void (*preview)(HDC dc,const RECT *rect,const CrosshairSettings *settings);
} CrosshairPanelApi;
void crosshair_panel_init(HINSTANCE instance,const wchar_t *texture_directory,const CrosshairPanelApi *api);
int crosshair_panel_toggle(HWND owner);
int crosshair_panel_visible(void);
HWND crosshair_panel_window(void);
void crosshair_panel_sync(void);
int crosshair_panel_message(MSG *message);
#ifdef SC_PANEL_EXPORT
int crosshair_panel_export_preview(const wchar_t *path);
#endif
#endif
