#ifndef CROSSHAIR_SETTINGS_IO_H
#define CROSSHAIR_SETTINGS_IO_H
#include "core.h"
#ifdef __cplusplus
extern "C" {
#endif
int crosshair_load_settings(const wchar_t *path,CrosshairSettings *out);
int crosshair_save_settings(const wchar_t *path,const CrosshairSettings *settings);
#ifdef __cplusplus
}
#endif
#endif
