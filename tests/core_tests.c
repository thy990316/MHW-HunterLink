#include "core.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <math.h>

static int failures;
#define CHECK(name,expr) do { if(expr) printf("PASS %s\n",name); else {printf("FAIL %s\n",name);++failures;} } while(0)

int main(void) {
    CrosshairSettings s; crosshair_defaults(&s); int key=-1,style=-1; wchar_t error[160];
    CHECK("default shortcut is F8",s.toggle_vk==0x77);
    CHECK("default menu shortcut is F9",s.menu_vk==0x78);
    CHECK("default Chinese menu notices",wcsstr(s.message_menu_open,L"已打开")&&wcsstr(s.message_menu_closed,L"已关闭"));
    CHECK("default cross preset",s.style==CROSSHAIR_CROSS&&s.gap==4);
    CHECK("default platform theme and compact size",s.platform.theme==PLATFORM_THEME_PORCELAIN&&s.platform.panel_width==960&&s.platform.panel_height==660);
    CHECK("default platform scale and opacity",fabsf(s.platform.scale-1.0f)<.00001f&&fabsf(s.platform.opacity-.94f)<.00001f);
    CHECK("combined combat module is enabled",s.facing.enabled&&s.facing.toggle_vk==0x75&&s.facing.attack_count==2);
    CHECK("case-insensitive preset",crosshair_parse_style(L"dIaMoNd",&style)&&style==CROSSHAIR_DIAMOND);
    CHECK("supported hotkeys",crosshair_parse_vk(L"f12",&key)&&key==0x7b);
    CHECK("disabled hotkey",crosshair_parse_vk(L"none",&key)&&key==0);
    const wchar_t valid[]=L"[ScreenCrosshair]\nEnabled=0\nStyle=Hunter\nImageFile=mycrosshair.png\nOffsetX=-12.5\nChatNotifications=1\n";
    CHECK("parse valid configuration",crosshair_parse_config(valid,&s,error,160)&&!s.enabled&&s.style==CROSSHAIR_HUNTER&&s.offset_x==-12.5f);
    CHECK("chat enabled by configuration",s.chat_enabled);
    CHECK("new branded config section",crosshair_parse_config(L"[HunterLink]\nPlatformTheme=2\nPlatformPage=4\nPlatformScale=1.2\nPlatformOpacity=0.82\nPlatformWidth=900\nPlatformHeight=620\nCameraFacingToggleKey=F6\nCameraFacingAttackKeys=LMB,RMB\n",&s,error,160)&&s.platform.theme==PLATFORM_THEME_GRAPHITE&&s.platform.page==4&&fabsf(s.platform.scale-1.2f)<.00001f&&fabsf(s.platform.opacity-.82f)<.00001f&&s.platform.panel_width==900&&s.platform.panel_height==620&&s.facing.toggle_vk==0x75&&s.facing.attack_count==2);
    CHECK("native module settings parse",crosshair_parse_config(L"[HunterLink]\nOneTouchGatheringEnabled=1\nOneTouchGatherAll=0\nOneTouchGatheringKey=F1\nQuickGatheringEnabled=1\nQuickGatheringKey=E\nAutoPickupEnabled=1\nAutoPickupDrops=0\nAutoPickupKey=F2\nPouchResetEnabled=1\nPouchRefill=1\nPouchSendExtras=0\nPouchAmmo=1\nPouchResetKey=F3\n",&s,error,160)&&s.one_touch_enabled&& !s.one_touch_gather_all&&s.one_touch_vk==0x70&&s.quick_gathering_enabled&&s.quick_gathering_vk=='E'&&s.auto_pickup_enabled&&!s.auto_pickup_drops&&s.auto_pickup_vk==0x71&&s.pouch_enabled&&s.pouch_refill&&!s.pouch_send_extras&&s.pouch_ammo&&s.pouch_vk==0x72);
    CHECK("seven visual themes parse",crosshair_parse_config(L"[HunterLink]\nPlatformTheme=6\n",&s,error,160)&&s.platform.theme==PLATFORM_THEME_SAND);
    CHECK("theme index outside imported palette rejected",!crosshair_parse_config(L"[HunterLink]\nPlatformTheme=7\n",&s,error,160));
    CHECK("gathering page index is accepted",crosshair_parse_config(L"[HunterLink]\nPlatformPage=6\n",&s,error,160)&&s.platform.page==6);
    CHECK("platform page index above catalog rejected",!crosshair_parse_config(L"[HunterLink]\nPlatformPage=7\n",&s,error,160));
    CHECK("invalid platform dimensions rejected",!crosshair_parse_config(L"[HunterLink]\nPlatformWidth=700\n",&s,error,160));
    CHECK("invalid platform transparency rejected",!crosshair_parse_config(L"[HunterLink]\nPlatformOpacity=1.1\n",&s,error,160));
    CHECK("legacy config section remains readable",crosshair_parse_config(L"[ScreenCrosshair]\nEnabled=0\nMenuKey=F9\n",&s,error,160)&&!s.enabled&&s.menu_vk==0x78);
    CHECK("legacy theme choice keeps its dark appearance",crosshair_parse_config(L"[ScreenCrosshair]\nPlatformTheme=1\n",&s,error,160)&&s.platform.theme==PLATFORM_THEME_GRAPHITE);
    CHECK("unsafe relative texture path rejected",!crosshair_parse_config(L"[ScreenCrosshair]\nImageFile=..\\outside.png\n",&s,error,160));
    CHECK("unknown options rejected",!crosshair_parse_config(L"[ScreenCrosshair]\nTypo=1\n",&s,error,160));
    CHECK("invalid enum rejected",!crosshair_parse_config(L"[ScreenCrosshair]\nStyle=unknown\n",&s,error,160));
    CHECK("old configuration keeps default F9",s.menu_vk==0x78);
    CHECK("custom menu key",crosshair_parse_config(L"[ScreenCrosshair]\nMenuKey=F12\nNotifySettingsMenu=0\n",&s,error,160)&&s.menu_vk==0x7b&&!s.menu_chat);
    CHECK("duplicate menu binding rejected",!crosshair_parse_config(L"[ScreenCrosshair]\nMenuKey=F8\n",&s,error,160));
    CHECK("duplicate module binding rejected",!crosshair_parse_config(L"[HunterLink]\nAutoPickupKey=F8\n",&s,error,160));
    CHECK("Unicode is not a virtual key",!crosshair_parse_vk(L"中",&key));
    CHECK("long malformed F key rejected",!crosshair_parse_vk(L"F9extra",&key));
    CHECK("NaN rejected",!crosshair_parse_config(L"[ScreenCrosshair]\nSize=NaN\n",&s,error,160));
    CHECK("infinity rejected",!crosshair_parse_config(L"[ScreenCrosshair]\nImageWidth=inf\n",&s,error,160));
    crosshair_defaults(&s);s.menu_vk=0x7b;s.style=CROSSHAIR_IMAGE;s.opacity=.37f;s.offset_x=-67;s.image_rotation=45;s.image_anchor_y=.13f;
    wcscpy(s.image_file,L"自定义准星.png");wcscpy(s.message_menu_open,L"[HunterLink] 面板打开测试");
    s.one_touch_enabled=1;s.one_touch_gather_all=0;s.quick_gathering_enabled=1;s.quick_gathering_vk='E';s.auto_pickup_enabled=1;s.auto_pickup_tracks=0;s.pouch_enabled=1;s.pouch_send_extras=0;s.one_touch_vk=0x70;s.auto_pickup_vk=0x71;s.pouch_vk=0x72;
    s.platform.theme=PLATFORM_THEME_PINE;s.platform.page=3;s.platform.scale=1.17f;s.platform.opacity=.82f;s.platform.panel_width=900;s.platform.panel_height=620;s.facing.enabled=0;
    wchar_t formatted[16384];CrosshairSettings roundtrip;
    CHECK("complete configuration serialization",crosshair_format_config(&s,formatted,16384));
    CHECK("new configuration branding is serialized",wcsstr(formatted,L"[HunterLink]")!=NULL&&wcsstr(formatted,L"HUNTERLINK 0.5.5-dev")!=NULL);
    CHECK("serialized configuration parses",crosshair_parse_config(formatted,&roundtrip,error,160));
    CHECK("menu key and messages roundtrip",roundtrip.menu_vk==s.menu_vk&&!wcscmp(roundtrip.message_menu_open,s.message_menu_open));
    CHECK("image settings roundtrip",roundtrip.style==CROSSHAIR_IMAGE&&!wcscmp(roundtrip.image_file,s.image_file)&&roundtrip.image_rotation==45&&fabsf(roundtrip.opacity-.37f)<.00001f&&fabsf(roundtrip.image_anchor_y-.13f)<.00001f);
    CHECK("native module settings roundtrip",roundtrip.one_touch_enabled&& !roundtrip.one_touch_gather_all&&roundtrip.quick_gathering_enabled&&roundtrip.quick_gathering_vk=='E'&&roundtrip.auto_pickup_enabled&&!roundtrip.auto_pickup_tracks&&roundtrip.pouch_enabled&&!roundtrip.pouch_send_extras&&roundtrip.one_touch_vk==0x70&&roundtrip.auto_pickup_vk==0x71&&roundtrip.pouch_vk==0x72);
    CHECK("platform settings and combat module roundtrip",roundtrip.platform.theme==s.platform.theme&&roundtrip.platform.page==s.platform.page&&fabsf(roundtrip.platform.scale-s.platform.scale)<.00001f&&fabsf(roundtrip.platform.opacity-s.platform.opacity)<.00001f&&roundtrip.platform.panel_width==s.platform.panel_width&&roundtrip.platform.panel_height==s.platform.panel_height&&!roundtrip.facing.enabled);
    CHECK("undersized serialization rejected",!crosshair_format_config(&s,formatted,16));
    CrosshairPattern p; size_t first=0; const unsigned char bytes[]={0,0x48,0x8b,0x7f,0x90};
    CHECK("parse signature",crosshair_parse_pattern("48 8B ? 90",&p));
    CHECK("unique signature scan",crosshair_scan(bytes,sizeof(bytes),&p,&first)==1&&first==1);
    return failures?1:0;
}
