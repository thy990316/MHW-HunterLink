#include "core.h"
#include <wchar.h>
#include <wctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static int equal_ci(const wchar_t *a, const wchar_t *b) {
    while (*a && towupper(*a) == towupper(*b)) { ++a; ++b; }
    return !*a && !*b;
}
static wchar_t *trim(wchar_t *s) {
    while (iswspace(*s)) ++s;
    size_t n = wcslen(s);
    while (n && iswspace(s[n - 1])) s[--n] = 0;
    return s;
}
static int copy_value(wchar_t *out, size_t capacity, const wchar_t *value) {
    size_t n = wcslen(value);
    if (n >= capacity) return 0;
    wmemcpy(out, value, n + 1);
    return 1;
}
static int parse_bool(const wchar_t *value, int *out) {
    if (equal_ci(value,L"1") || equal_ci(value,L"true") || equal_ci(value,L"yes")) { *out=1; return 1; }
    if (equal_ci(value,L"0") || equal_ci(value,L"false") || equal_ci(value,L"no")) { *out=0; return 1; }
    return 0;
}
static int parse_float(const wchar_t *text, float minimum, float maximum, float *out) {
    wchar_t *end = NULL;
    float value = wcstof(text, &end);
    if (end == text || *end || value != value || value < minimum || value > maximum) return 0;
    *out = value;
    return 1;
}
void crosshair_defaults(CrosshairSettings *s) {
    memset(s, 0, sizeof(*s));
    s->enabled=1; s->style=CROSSHAIR_CROSS; s->show_dot=1;
    s->hide_unfocused=1; s->hide_without_player=1; s->chat_enabled=1; s->menu_chat=1; s->reload_images=1;
    s->menu_vk=0x78; s->toggle_vk=0x77; s->next_style_vk=0x79; s->next_image_vk=0x7a; s->reload_vk=0x2d;
    s->one_touch_enabled=0; s->one_touch_gather_all=1; s->one_touch_mine_all=1; s->one_touch_carve_all=1;
    s->quick_gathering_enabled=1; s->quick_gathering_vk='E';
    s->auto_pickup_enabled=0; s->auto_pickup_drops=1; s->auto_pickup_tracks=1; s->auto_pickup_gathering=1; s->auto_pickup_insects=1;
    s->pouch_enabled=0; s->pouch_refill=1; s->pouch_send_extras=1; s->pouch_ammo=1;
    s->one_touch_vk=0x70; s->auto_pickup_vk=0x71; s->pouch_vk=0x22;
    s->size=14; s->gap=4; s->thickness=2; s->outline=1; s->opacity=1;
    s->color[0]=0.2f; s->color[1]=1; s->color[2]=0.8f;
    s->image_width=48; s->image_anchor_x=0.5f; s->image_anchor_y=0.5f;
    wcscpy(s->image_file,L"hunter_amber.png");
    wcscpy(s->message_on,L"[准星] 已开启");
    wcscpy(s->message_off,L"[准星] 已关闭");
    wcscpy(s->message_style,L"[准星] 当前样式已切换");
    wcscpy(s->message_image,L"[准星] 已切换自定义准星图片");
    wcscpy(s->message_reload,L"[准星] 图片已刷新");
    wcscpy(s->message_image_error,L"[准星] 图片加载失败，暂用空心十字");
    wcscpy(s->message_menu_open,L"[准星] 设置面板已打开");
    wcscpy(s->message_menu_closed,L"[准星] 设置面板已关闭");
    wcscpy(s->message_one_touch,L"[HunterLink] 一触采集已开启");
    wcscpy(s->message_auto_pickup,L"[HunterLink] 自动拾取已开启");
    wcscpy(s->message_pouch,L"[HunterLink] 物品箱整理与补充已开启");
    s->facing.enabled=1;s->facing.notifications=1;s->facing.notify_on_load=1;s->facing.ignore_cursor=1;
    s->facing.toggle_vk=0x75;s->facing.attack_keys[0]=1;s->facing.attack_keys[1]=2;s->facing.attack_count=2;
    wcscpy(s->facing.message_on,L"[HunterLink] 屏幕朝向攻击已开启");
    wcscpy(s->facing.message_off,L"[HunterLink] 屏幕朝向攻击已关闭");
    s->platform.theme=PLATFORM_THEME_PORCELAIN;s->platform.page=0;
    s->platform.scale=1.0f;s->platform.opacity=.94f;s->platform.panel_width=960;s->platform.panel_height=660;
}
int crosshair_parse_vk(const wchar_t *text, int *out) {
    if (!text || !*text) return 0;
    if (!text[1] && ((*text>=L'A'&&*text<=L'Z')||(*text>=L'a'&&*text<=L'z')||(*text>=L'0'&&*text<=L'9'))) { *out=(int)towupper(*text); return 1; }
    if ((towupper(text[0])==L'F') && iswdigit(text[1])) {
        wchar_t *end=NULL;long n=wcstol(text+1,&end,10);
        if(end&&!*end&&n>=1&&n<=24) { *out=0x6f+(int)n; return 1; }
    }
    struct { const wchar_t *name; int vk; } names[]={
        {L"INSERT",0x2d},{L"DELETE",0x2e},{L"HOME",0x24},{L"END",0x23},
        {L"PAGEUP",0x21},{L"PAGEDOWN",0x22},{L"PAUSE",0x13},{L"NONE",0},
        {L"LMB",1},{L"LBUTTON",1},{L"RMB",2},{L"RBUTTON",2},{L"MMB",4},{L"MBUTTON",4},{L"XBUTTON1",5},{L"XBUTTON2",6}
    };
    for (size_t i=0;i<sizeof(names)/sizeof(names[0]);++i)
        if (equal_ci(text,names[i].name)) { *out=names[i].vk; return 1; }
    return 0;
}
int crosshair_parse_style(const wchar_t *t, int *style) {
    static const wchar_t *names[]={L"Dot",L"Cross",L"Ring",L"Brackets",L"Diamond",L"Hunter",L"Image"};
    for (int i=0;i<CROSSHAIR_STYLE_COUNT;++i) if (equal_ci(t,names[i])) { *style=i; return 1; }
    return 0;
}
int crosshair_parse_config(const wchar_t *text, CrosshairSettings *out, wchar_t *error, size_t error_count) {
    CrosshairSettings next; crosshair_defaults(&next);
    if (!text || wcslen(text)>65536) goto invalid;
    wchar_t *buffer=malloc((wcslen(text)+1)*sizeof(wchar_t));
    if (!buffer) goto invalid;
    wcscpy(buffer,text); int section=0, found=0, legacy_section=0; size_t line_number=0;
    wchar_t *cursor=buffer;
    while (*cursor) {
        wchar_t *line=cursor; wchar_t *end=wcschr(cursor,L'\n');
        if (end) { *end=0; cursor=end+1; } else cursor+=wcslen(cursor);
        ++line_number;
        size_t n=wcslen(line); if(n && line[n-1]==L'\r')line[n-1]=0;
        wchar_t *key=trim(line);
        if(!*key || *key==L';' || *key==L'#')continue;
        if(*key==L'[') { int current=equal_ci(key,L"[HunterLink]"),legacy=equal_ci(key,L"[ScreenCrosshair]"); section=current||legacy; legacy_section=legacy; if(section)found=1; continue; }
        if(!section)continue;
        wchar_t *equals=wcschr(key,L'=');
        if(!equals) { if(error_count)swprintf(error,error_count,L"第 %zu 行缺少 =",line_number); free(buffer); return 0; }
        *equals=0; key=trim(key); wchar_t *value=trim(equals+1); int ok=1;
        if(equal_ci(key,L"Enabled"))ok=parse_bool(value,&next.enabled);
        else if(equal_ci(key,L"Style"))ok=crosshair_parse_style(value,&next.style);
        else if(equal_ci(key,L"CenterDot"))ok=parse_bool(value,&next.show_dot);
        else if(equal_ci(key,L"HideWhenUnfocused"))ok=parse_bool(value,&next.hide_unfocused);
        else if(equal_ci(key,L"HideWithoutPlayer"))ok=parse_bool(value,&next.hide_without_player);
        else if(equal_ci(key,L"ChatNotifications"))ok=parse_bool(value,&next.chat_enabled);
        else if(equal_ci(key,L"NotifySettingsMenu"))ok=parse_bool(value,&next.menu_chat);
        else if(equal_ci(key,L"ReloadImagesHotkeyEnabled"))ok=parse_bool(value,&next.reload_images);
        else if(equal_ci(key,L"ToggleKey"))ok=crosshair_parse_vk(value,&next.toggle_vk);
        else if(equal_ci(key,L"MenuKey"))ok=crosshair_parse_vk(value,&next.menu_vk);
        else if(equal_ci(key,L"NextStyleKey"))ok=crosshair_parse_vk(value,&next.next_style_vk);
        else if(equal_ci(key,L"NextImageKey"))ok=crosshair_parse_vk(value,&next.next_image_vk);
        else if(equal_ci(key,L"ReloadImagesKey"))ok=crosshair_parse_vk(value,&next.reload_vk);
        else if(equal_ci(key,L"OneTouchGatheringEnabled"))ok=parse_bool(value,&next.one_touch_enabled);
        else if(equal_ci(key,L"OneTouchGatherAll"))ok=parse_bool(value,&next.one_touch_gather_all);
        else if(equal_ci(key,L"OneTouchMineAll"))ok=parse_bool(value,&next.one_touch_mine_all);
        else if(equal_ci(key,L"OneTouchCarveAll"))ok=parse_bool(value,&next.one_touch_carve_all);
        else if(equal_ci(key,L"OneTouchGatheringKey"))ok=crosshair_parse_vk(value,&next.one_touch_vk);
        else if(equal_ci(key,L"QuickGatheringEnabled"))ok=parse_bool(value,&next.quick_gathering_enabled);
        else if(equal_ci(key,L"QuickGatheringKey"))ok=crosshair_parse_vk(value,&next.quick_gathering_vk);
        else if(equal_ci(key,L"AutoPickupEnabled"))ok=parse_bool(value,&next.auto_pickup_enabled);
        else if(equal_ci(key,L"AutoPickupDrops"))ok=parse_bool(value,&next.auto_pickup_drops);
        else if(equal_ci(key,L"AutoPickupTracks"))ok=parse_bool(value,&next.auto_pickup_tracks);
        else if(equal_ci(key,L"AutoPickupGathering"))ok=parse_bool(value,&next.auto_pickup_gathering);
        else if(equal_ci(key,L"AutoPickupInsects"))ok=parse_bool(value,&next.auto_pickup_insects);
        else if(equal_ci(key,L"AutoPickupKey"))ok=crosshair_parse_vk(value,&next.auto_pickup_vk);
        else if(equal_ci(key,L"PouchResetEnabled"))ok=parse_bool(value,&next.pouch_enabled);
        else if(equal_ci(key,L"PouchRefill"))ok=parse_bool(value,&next.pouch_refill);
        else if(equal_ci(key,L"PouchSendExtras"))ok=parse_bool(value,&next.pouch_send_extras);
        else if(equal_ci(key,L"PouchAmmo"))ok=parse_bool(value,&next.pouch_ammo);
        else if(equal_ci(key,L"PouchResetKey"))ok=crosshair_parse_vk(value,&next.pouch_vk);
        else if(equal_ci(key,L"MessageOneTouch"))ok=copy_value(next.message_one_touch,CROSSHAIR_TEXT_MAX,value);
        else if(equal_ci(key,L"MessageAutoPickup"))ok=copy_value(next.message_auto_pickup,CROSSHAIR_TEXT_MAX,value);
        else if(equal_ci(key,L"MessagePouch"))ok=copy_value(next.message_pouch,CROSSHAIR_TEXT_MAX,value);
        else if(equal_ci(key,L"Size"))ok=parse_float(value,2,150,&next.size);
        else if(equal_ci(key,L"Gap"))ok=parse_float(value,0,100,&next.gap);
        else if(equal_ci(key,L"Thickness"))ok=parse_float(value,.5f,16,&next.thickness);
        else if(equal_ci(key,L"Outline"))ok=parse_float(value,0,8,&next.outline);
        else if(equal_ci(key,L"Opacity"))ok=parse_float(value,.05f,1,&next.opacity);
        else if(equal_ci(key,L"Red"))ok=parse_float(value,0,1,&next.color[0]);
        else if(equal_ci(key,L"Green"))ok=parse_float(value,0,1,&next.color[1]);
        else if(equal_ci(key,L"Blue"))ok=parse_float(value,0,1,&next.color[2]);
        else if(equal_ci(key,L"OffsetX"))ok=parse_float(value,-10000,10000,&next.offset_x);
        else if(equal_ci(key,L"OffsetY"))ok=parse_float(value,-10000,10000,&next.offset_y);
        else if(equal_ci(key,L"ImageWidth"))ok=parse_float(value,4,1024,&next.image_width);
        else if(equal_ci(key,L"ImageRotation"))ok=parse_float(value,-180,180,&next.image_rotation);
        else if(equal_ci(key,L"ImageAnchorX"))ok=parse_float(value,0,1,&next.image_anchor_x);
        else if(equal_ci(key,L"ImageAnchorY"))ok=parse_float(value,0,1,&next.image_anchor_y);
        else if(equal_ci(key,L"ImageFile")) {
            ok=copy_value(next.image_file,CROSSHAIR_PATH_MAX,value);
            if(ok) for(const wchar_t *p=value;*p;++p) if(*p==L'/'||*p==L'\\'||*p==L':')ok=0;
        }
        else if(equal_ci(key,L"MessageOn"))ok=copy_value(next.message_on,CROSSHAIR_TEXT_MAX,value);
        else if(equal_ci(key,L"MessageOff"))ok=copy_value(next.message_off,CROSSHAIR_TEXT_MAX,value);
        else if(equal_ci(key,L"MessageStyle"))ok=copy_value(next.message_style,CROSSHAIR_TEXT_MAX,value);
        else if(equal_ci(key,L"MessageImage"))ok=copy_value(next.message_image,CROSSHAIR_TEXT_MAX,value);
        else if(equal_ci(key,L"MessageReload"))ok=copy_value(next.message_reload,CROSSHAIR_TEXT_MAX,value);
        else if(equal_ci(key,L"MessageImageError"))ok=copy_value(next.message_image_error,CROSSHAIR_TEXT_MAX,value);
        else if(equal_ci(key,L"MessageMenuOpen"))ok=copy_value(next.message_menu_open,CROSSHAIR_TEXT_MAX,value);
        else if(equal_ci(key,L"MessageMenuClosed"))ok=copy_value(next.message_menu_closed,CROSSHAIR_TEXT_MAX,value);
        else if(equal_ci(key,L"CameraFacingEnabled"))ok=parse_bool(value,&next.facing.enabled);
        else if(equal_ci(key,L"CameraFacingNotifications"))ok=parse_bool(value,&next.facing.notifications);
        else if(equal_ci(key,L"CameraFacingNotifyOnLoad"))ok=parse_bool(value,&next.facing.notify_on_load);
        else if(equal_ci(key,L"CameraFacingIgnoreCursor"))ok=parse_bool(value,&next.facing.ignore_cursor);
        else if(equal_ci(key,L"CameraFacingToggleKey"))ok=crosshair_parse_vk(value,&next.facing.toggle_vk);
        else if(equal_ci(key,L"CameraFacingToggleModifiers")){wchar_t *end=NULL;long v=wcstol(value,&end,10);ok=end!=value&&!*end&&v>=0&&v<=7;if(ok)next.facing.toggle_modifiers=(int)v;}
        else if(equal_ci(key,L"CameraFacingAttackKeys")){
            next.facing.attack_count=0;wchar_t *part=value;
            for(;;){wchar_t *comma=wcschr(part,L',');if(comma)*comma=0;part=trim(part);int vk=-1;
                ok=crosshair_parse_vk(part,&vk)&&vk!=0&&next.facing.attack_count<CAMERA_MAX_ATTACK_KEYS;
                if(!ok)break;
                for(size_t i=0;i<next.facing.attack_count;++i)if(next.facing.attack_keys[i]==vk)ok=0;
                if(!ok)break;next.facing.attack_keys[next.facing.attack_count++]=vk;if(!comma)break;part=comma+1;
            }
            if(next.facing.attack_count==0)ok=0;
        }
        else if(equal_ci(key,L"CameraFacingMessageOn"))ok=copy_value(next.facing.message_on,CROSSHAIR_TEXT_MAX,value);
        else if(equal_ci(key,L"CameraFacingMessageOff"))ok=copy_value(next.facing.message_off,CROSSHAIR_TEXT_MAX,value);
        else if(equal_ci(key,L"PlatformTheme")){wchar_t *end=NULL;long v=wcstol(value,&end,10);ok=end!=value&&!*end&&v>=0&&(legacy_section?v<=2:v<PLATFORM_THEME_COUNT);if(ok)next.platform.theme=legacy_section?(v==1?PLATFORM_THEME_GRAPHITE:v==2?PLATFORM_THEME_SAND:PLATFORM_THEME_PORCELAIN):(int)v;}
        else if(equal_ci(key,L"PlatformPage")){wchar_t *end=NULL;long v=wcstol(value,&end,10);ok=end!=value&&!*end&&v>=0&&v<=6;if(ok)next.platform.page=(int)v;}
        else if(equal_ci(key,L"PlatformScale"))ok=parse_float(value,.7f,1.5f,&next.platform.scale);
        else if(equal_ci(key,L"PlatformOpacity"))ok=parse_float(value,.65f,1.0f,&next.platform.opacity);
        else if(equal_ci(key,L"PlatformWidth"))ok=parse_float(value,760,1700,&next.platform.panel_width);
        else if(equal_ci(key,L"PlatformHeight"))ok=parse_float(value,560,1200,&next.platform.panel_height);
        else { if(error_count)swprintf(error,error_count,L"第 %zu 行存在未知配置：%ls",line_number,key); free(buffer); return 0; }
        if(!ok) { if(error_count)swprintf(error,error_count,L"第 %zu 行的配置值无效：%ls",line_number,key); free(buffer); return 0; }
    }
    free(buffer);
    if(!found)goto invalid;
    if(!crosshair_validate_keys(&next)){if(error_count)swprintf(error,error_count,L"快捷键重复，请为每个动作选择不同按键");return 0;}
    *out=next; if(error_count)*error=0; return 1;
invalid:
    if(error_count)swprintf(error,error_count,L"配置缺失、过大或不是有效 UTF-8/UTF-16 文本");
    return 0;
}
int crosshair_parse_pattern(const char *text,CrosshairPattern *out) {
    CrosshairPattern p={0};
    while(*text) {
        while(isspace((unsigned char)*text))++text;
        if(!*text)break;
        if(p.length==sizeof(p.bytes))return 0;
        if(*text=='?') { ++text; if(*text=='?')++text; if(*text&&!isspace((unsigned char)*text))return 0; p.mask[p.length++]=0; }
        else { if(!isxdigit((unsigned char)text[0])||!isxdigit((unsigned char)text[1]))return 0;
            char pair[3]={text[0],text[1],0}; p.bytes[p.length]=(unsigned char)strtoul(pair,NULL,16);p.mask[p.length++]=0xff;text+=2;if(*text&&!isspace((unsigned char)*text))return 0; }
    }
    if(!p.length)return 0;*out=p;return 1;
}
size_t crosshair_scan(const unsigned char *data,size_t length,const CrosshairPattern *p,size_t *first) {
    if(!p->length||p->length>length)return 0;size_t count=0;
    for(size_t i=0;i<=length-p->length;++i){size_t j=0;for(;j<p->length;++j)if(p->mask[j]&&data[i+j]!=p->bytes[j])break;if(j==p->length){if(!count&&first)*first=i;++count;}}
    return count;
}

const wchar_t *crosshair_style_name(int style) {
    static const wchar_t *names[]={L"Dot",L"Cross",L"Ring",L"Brackets",L"Diamond",L"Hunter",L"Image"};
    return style>=0 && style<CROSSHAIR_STYLE_COUNT ? names[style] : L"Cross";
}
int crosshair_key_name(int vk,wchar_t *out,size_t capacity) {
    if(vk>=0x70 && vk<=0x87)return swprintf(out,capacity,L"F%d",vk-0x6f)>0;
    if((vk>='A'&&vk<='Z')||(vk>='0'&&vk<='9'))return swprintf(out,capacity,L"%lc",(wchar_t)vk)>0;
    const wchar_t *name=NULL;
    switch(vk){case 0:name=L"NONE";break;case 0x2d:name=L"INSERT";break;case 0x2e:name=L"DELETE";break;case 0x24:name=L"HOME";break;case 0x23:name=L"END";break;case 0x21:name=L"PAGEUP";break;case 0x22:name=L"PAGEDOWN";break;case 0x13:name=L"PAUSE";break;case 1:name=L"LMB";break;case 2:name=L"RMB";break;case 4:name=L"MMB";break;case 5:name=L"XBUTTON1";break;case 6:name=L"XBUTTON2";break;}
    return name && copy_value(out,capacity,name);
}
int crosshair_validate_keys(const CrosshairSettings *s) {
    int keys[]={s->toggle_vk,s->menu_vk,s->next_style_vk,s->next_image_vk,s->reload_vk,s->facing.toggle_vk,
        s->one_touch_vk,s->quick_gathering_vk,s->auto_pickup_vk,s->pouch_vk};
    for(size_t i=0;i<sizeof(keys)/sizeof(keys[0]);++i){wchar_t name[32];if(!crosshair_key_name(keys[i],name,32))return 0;for(size_t j=0;j<i;++j)if(keys[i] && keys[i]==keys[j])return 0;}
    return 1;
}
int crosshair_format_config(const CrosshairSettings *s,wchar_t *out,size_t capacity) {
    wchar_t keys[5][32],module_keys[3][32],quick_key[32],camera_key[32],attack_text[512]=L"";
    int vks[]={s->toggle_vk,s->menu_vk,s->next_style_vk,s->next_image_vk,s->reload_vk};
    if(!crosshair_validate_keys(s))return 0;
    for(size_t i=0;i<5;++i)if(!crosshair_key_name(vks[i],keys[i],32))return 0;
    int module_vks[]={s->one_touch_vk,s->auto_pickup_vk,s->pouch_vk};for(size_t i=0;i<3;++i)if(!crosshair_key_name(module_vks[i],module_keys[i],32))return 0;if(!crosshair_key_name(s->quick_gathering_vk,quick_key,32))return 0;
    if(!crosshair_key_name(s->facing.toggle_vk,camera_key,32))return 0;
    size_t attack_used=0;
    for(size_t i=0;i<s->facing.attack_count;++i){wchar_t name[32];if(!crosshair_key_name(s->facing.attack_keys[i],name,32))return 0;int wrote=swprintf(attack_text+attack_used,512-attack_used,L"%ls%ls",i?L",":L"",name);if(wrote<0||(size_t)wrote>=512-attack_used)return 0;attack_used+=(size_t)wrote;}
    if(!attack_used)return 0;
    int n=swprintf(out,capacity,
        L"; HUNTERLINK 0.5.5-dev | UTF-8 | F9 in-game settings\r\n"
        L"[HunterLink]\r\nEnabled=%d\r\nStyle=%ls\r\n"
        L"ToggleKey=%ls\r\nMenuKey=%ls\r\nNextStyleKey=%ls\r\nNextImageKey=%ls\r\nReloadImagesKey=%ls\r\n"
        L"ReloadImagesHotkeyEnabled=%d\r\nOneTouchGatheringEnabled=%d\r\nOneTouchGatherAll=%d\r\nOneTouchMineAll=%d\r\nOneTouchCarveAll=%d\r\nOneTouchGatheringKey=%ls\r\nQuickGatheringEnabled=%d\r\nQuickGatheringKey=%ls\r\n"
        L"AutoPickupEnabled=%d\r\nAutoPickupDrops=%d\r\nAutoPickupTracks=%d\r\nAutoPickupGathering=%d\r\nAutoPickupInsects=%d\r\nAutoPickupKey=%ls\r\n"
        L"PouchResetEnabled=%d\r\nPouchRefill=%d\r\nPouchSendExtras=%d\r\nPouchAmmo=%d\r\nPouchResetKey=%ls\r\n"
        L"MessageOneTouch=%ls\r\nMessageAutoPickup=%ls\r\nMessagePouch=%ls\r\n"
        L"Size=%.6g\r\nGap=%.6g\r\nThickness=%.6g\r\nOutline=%.6g\r\nOpacity=%.6g\r\n"
        L"Red=%.6g\r\nGreen=%.6g\r\nBlue=%.6g\r\nOffsetX=%.6g\r\nOffsetY=%.6g\r\n"
        L"ImageFile=%ls\r\nImageWidth=%.6g\r\nImageRotation=%.6g\r\nImageAnchorX=%.6g\r\nImageAnchorY=%.6g\r\n"
        L"CenterDot=%d\r\nHideWhenUnfocused=%d\r\nHideWithoutPlayer=%d\r\nChatNotifications=%d\r\nNotifySettingsMenu=%d\r\n"
        L"MessageOn=%ls\r\nMessageOff=%ls\r\nMessageStyle=%ls\r\nMessageImage=%ls\r\nMessageReload=%ls\r\nMessageImageError=%ls\r\n"
        L"MessageMenuOpen=%ls\r\nMessageMenuClosed=%ls\r\n"
        L"CameraFacingEnabled=%d\r\nCameraFacingNotifications=%d\r\nCameraFacingNotifyOnLoad=%d\r\nCameraFacingIgnoreCursor=%d\r\n"
        L"CameraFacingToggleKey=%ls\r\nCameraFacingToggleModifiers=%d\r\nCameraFacingAttackKeys=%ls\r\n"
        L"CameraFacingMessageOn=%ls\r\nCameraFacingMessageOff=%ls\r\n"
        L"PlatformTheme=%d\r\nPlatformPage=%d\r\nPlatformScale=%.6g\r\nPlatformOpacity=%.6g\r\nPlatformWidth=%.6g\r\nPlatformHeight=%.6g\r\n",
        s->enabled,crosshair_style_name(s->style),keys[0],keys[1],keys[2],keys[3],keys[4],
        s->reload_images,s->one_touch_enabled,s->one_touch_gather_all,s->one_touch_mine_all,s->one_touch_carve_all,module_keys[0],s->quick_gathering_enabled,quick_key,
        s->auto_pickup_enabled,s->auto_pickup_drops,s->auto_pickup_tracks,s->auto_pickup_gathering,s->auto_pickup_insects,module_keys[1],
        s->pouch_enabled,s->pouch_refill,s->pouch_send_extras,s->pouch_ammo,module_keys[2],s->message_one_touch,s->message_auto_pickup,s->message_pouch,
        s->size,s->gap,s->thickness,s->outline,s->opacity,s->color[0],s->color[1],s->color[2],s->offset_x,s->offset_y,
        s->image_file,s->image_width,s->image_rotation,s->image_anchor_x,s->image_anchor_y,
        s->show_dot,s->hide_unfocused,s->hide_without_player,s->chat_enabled,s->menu_chat,
        s->message_on,s->message_off,s->message_style,s->message_image,s->message_reload,s->message_image_error,s->message_menu_open,s->message_menu_closed,
        s->facing.enabled,s->facing.notifications,s->facing.notify_on_load,s->facing.ignore_cursor,camera_key,s->facing.toggle_modifiers,attack_text,s->facing.message_on,s->facing.message_off,
        s->platform.theme,s->platform.page,s->platform.scale,s->platform.opacity,s->platform.panel_width,s->platform.panel_height);
    if(n<0||(size_t)n>=capacity)return 0;
    CrosshairSettings check;wchar_t error[160];
    return crosshair_parse_config(out,&check,error,160);
}
