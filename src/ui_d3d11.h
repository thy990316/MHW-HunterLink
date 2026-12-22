#ifndef HUNTERLINK_UI_D3D11_H
#define HUNTERLINK_UI_D3D11_H
#include <windows.h>
#include "core.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    void (*read)(CrosshairSettings *out);
    void (*commit)(const CrosshairSettings *settings);
    int (*save)(const CrosshairSettings *settings);
    void (*notify)(int event);
    void (*log)(const char *text);
} HunterLinkUiApi;
int hunterlink_ui_start(HMODULE module,const HunterLinkUiApi *api);
int hunterlink_ui_visible(void);
void hunterlink_ui_set_visible(int visible);
void hunterlink_ui_request_toggle(void);
void hunterlink_ui_set_menu_key(int vk);
void hunterlink_ui_reload_image(void);
#ifdef __cplusplus
}
#endif
#endif
