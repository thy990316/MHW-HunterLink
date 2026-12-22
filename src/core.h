#ifndef CROSSHAIR_CORE_H
#define CROSSHAIR_CORE_H
#include <stddef.h>
#include <stdint.h>

#define CROSSHAIR_STYLE_COUNT 7
#define CROSSHAIR_PATH_MAX 260
#define CROSSHAIR_TEXT_MAX 512
#define CROSSHAIR_KEY_MAX 32

typedef enum {
    CROSSHAIR_DOT, CROSSHAIR_CROSS, CROSSHAIR_RING, CROSSHAIR_BRACKETS,
    CROSSHAIR_DIAMOND, CROSSHAIR_HUNTER, CROSSHAIR_IMAGE
 } CrosshairStyle;

enum { CAMERA_MOD_CTRL=1, CAMERA_MOD_ALT=2, CAMERA_MOD_SHIFT=4, CAMERA_MAX_ATTACK_KEYS=16 };
typedef struct {
    int enabled, notifications, ignore_cursor, notify_on_load;
    int toggle_vk, toggle_modifiers;
    int attack_keys[CAMERA_MAX_ATTACK_KEYS];
    size_t attack_count;
    wchar_t message_on[CROSSHAIR_TEXT_MAX], message_off[CROSSHAIR_TEXT_MAX];
} CameraFacingSettings;

enum { PLATFORM_THEME_PORCELAIN=0, PLATFORM_THEME_MIST=1, PLATFORM_THEME_GRAPHITE=2, PLATFORM_THEME_BAY=3, PLATFORM_THEME_PINE=4, PLATFORM_THEME_IRIS=5, PLATFORM_THEME_SAND=6, PLATFORM_THEME_COUNT=7 };
typedef struct {
    int theme, page;
    float scale, opacity, panel_width, panel_height;
} InterfaceSettings;

typedef struct {
    int enabled, style, show_dot, hide_unfocused, hide_without_player;
    int chat_enabled, menu_chat, reload_images;
    int toggle_vk, menu_vk, next_style_vk, next_image_vk, reload_vk;
    int one_touch_enabled, one_touch_gather_all, one_touch_mine_all, one_touch_carve_all;
    int quick_gathering_enabled, quick_gathering_vk;
    int auto_pickup_enabled, auto_pickup_drops, auto_pickup_tracks, auto_pickup_gathering, auto_pickup_insects;
    int pouch_enabled, pouch_refill, pouch_send_extras, pouch_ammo;
    int one_touch_vk, auto_pickup_vk, pouch_vk;
    float size, gap, thickness, outline, opacity;
    float color[3], offset_x, offset_y;
    float image_width, image_rotation, image_anchor_x, image_anchor_y;
    wchar_t image_file[CROSSHAIR_PATH_MAX];
    wchar_t message_on[CROSSHAIR_TEXT_MAX], message_off[CROSSHAIR_TEXT_MAX];
    wchar_t message_style[CROSSHAIR_TEXT_MAX], message_image[CROSSHAIR_TEXT_MAX];
    wchar_t message_reload[CROSSHAIR_TEXT_MAX], message_image_error[CROSSHAIR_TEXT_MAX];
    wchar_t message_menu_open[CROSSHAIR_TEXT_MAX], message_menu_closed[CROSSHAIR_TEXT_MAX];
    wchar_t message_one_touch[CROSSHAIR_TEXT_MAX], message_auto_pickup[CROSSHAIR_TEXT_MAX], message_pouch[CROSSHAIR_TEXT_MAX];
    CameraFacingSettings facing;
    InterfaceSettings platform;
} CrosshairSettings;

typedef struct { unsigned char bytes[128], mask[128]; size_t length; } CrosshairPattern;
#ifdef __cplusplus
extern "C" {
#endif
void crosshair_defaults(CrosshairSettings *settings);
int crosshair_parse_style(const wchar_t *text, int *style);
int crosshair_parse_vk(const wchar_t *text, int *vk);
int crosshair_parse_config(const wchar_t *text, CrosshairSettings *out, wchar_t *error, size_t error_count);
const wchar_t *crosshair_style_name(int style);
int crosshair_key_name(int vk, wchar_t *out, size_t capacity);
int crosshair_validate_keys(const CrosshairSettings *settings);
int crosshair_format_config(const CrosshairSettings *settings, wchar_t *out, size_t capacity);
int crosshair_parse_pattern(const char *text, CrosshairPattern *out);
size_t crosshair_scan(const unsigned char *data, size_t length, const CrosshairPattern *pattern, size_t *first);
#ifdef __cplusplus
}
#endif
#endif
