#ifndef HUNTERLINK_NATIVE_MODULES_H
#define HUNTERLINK_NATIVE_MODULES_H
#include <windows.h>
#include "core.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef void *(*HunterLinkSingletonFn)(size_t index);
typedef void *(*HunterLinkPlayerFn)(void *system);
typedef void (*HunterLinkNoticeFn)(const wchar_t *text);
typedef void (*HunterLinkLogFn)(const char *text);
void hunterlink_modules_init(unsigned char *image, SIZE_T image_size, HunterLinkSingletonFn singleton, HunterLinkPlayerFn player, HunterLinkNoticeFn notice, HunterLinkLogFn log);
int hunterlink_modules_ready(void);
void hunterlink_modules_update(CrosshairSettings *settings, void *player, int focused);
void hunterlink_modules_animation_update(void *layer);
#ifdef __cplusplus
}
#endif
#endif
