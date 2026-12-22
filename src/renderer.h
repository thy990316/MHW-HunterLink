#ifndef CROSSHAIR_RENDERER_H
#define CROSSHAIR_RENDERER_H
#include <windows.h>
#include "core.h"
void crosshair_renderer_start(HMODULE module);
void crosshair_renderer_publish(const CrosshairSettings *settings,int enabled,int player_ready);
void crosshair_renderer_reload_image(void);
int crosshair_renderer_take_settings(CrosshairSettings *out);
int crosshair_renderer_next_notice(wchar_t *out,size_t capacity);
#endif
