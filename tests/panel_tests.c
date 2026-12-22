#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <wchar.h>
#include "panel.h"
#include "settings_io.h"
static int failures,opens,closes,saves,changes;
static CrosshairSettings current;
static wchar_t save_path[32768];
#define CHECK(name,expr) do{if(expr)printf("PASS %s\n",name);else{printf("FAIL %s\n",name);++failures;}}while(0)
static void read_state(CrosshairSettings *out){*out=current;}
static void change_state(const CrosshairSettings *s){current=*s;++changes;}
static int save_state(const CrosshairSettings *s){++saves;return crosshair_save_settings(save_path,s);}
static void event(int e){if(e==SC_EVENT_MENU_OPEN)++opens;if(e==SC_EVENT_MENU_CLOSED)++closes;}
static void command(HWND w,int id,int notification){SendMessageW(w,WM_COMMAND,MAKEWPARAM(id,notification),(LPARAM)GetDlgItem(w,id));}
static void pick_key(HWND w,int id,int vk){HWND c=GetDlgItem(w,id);int count=(int)SendMessageW(c,CB_GETCOUNT,0,0);for(int i=0;i<count;++i)if(SendMessageW(c,CB_GETITEMDATA,i,0)==vk){SendMessageW(c,CB_SETCURSEL,i,0);command(w,id,CBN_SELCHANGE);return;}}
int wmain(int argc,wchar_t **argv){
    if(argc!=2&&argc!=3)return 2;
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    wchar_t temp[32768];GetTempPathW(32768,temp);swprintf(save_path,32768,L"%lsCrosshairPanelTests-%lu.ini",temp,GetCurrentProcessId());
    crosshair_defaults(&current);
    CrosshairPanelApi api={read_state,change_state,save_state,event,NULL,NULL};
    crosshair_panel_init(GetModuleHandleW(NULL),argv[1],&api);
    CHECK("open settings panel",crosshair_panel_toggle(NULL)&&crosshair_panel_visible()&&opens==1);
    HWND w=crosshair_panel_window();
    CHECK("settings has preview, save and close",GetDlgItem(w,SC_PANEL_PREVIEW)&&GetDlgItem(w,IDOK)&&GetDlgItem(w,IDCANCEL));
    CHECK("F9 binding displayed",SendDlgItemMessageW(w,SC_PANEL_KEY+1,CB_GETCURSEL,0,0)==8);
    SendDlgItemMessageW(w,SC_PANEL_STYLE,CB_SETCURSEL,CROSSHAIR_RING,0);command(w,SC_PANEL_STYLE,CBN_SELCHANGE);
    CHECK("style selector changes live state",current.style==CROSSHAIR_RING&&changes>0);
    HWND slider=GetDlgItem(w,SC_PANEL_SLIDER);SendMessageW(slider,TBM_SETPOS,TRUE,51);SendMessageW(w,WM_HSCROLL,TB_THUMBPOSITION,(LPARAM)slider);
    CHECK("slider applies immediately",current.size==25.5f);
    SendDlgItemMessageW(w,SC_PANEL_ENABLED,BM_CLICK,0,0);
    CHECK("enabled checkbox updates live state",!current.enabled);
    pick_key(w,SC_PANEL_KEY+1,0x77);
    CHECK("duplicate shortcut rejected by panel",current.menu_vk==0x78);
    pick_key(w,SC_PANEL_KEY+1,0x7b);
    CHECK("menu shortcut can be rebound",current.menu_vk==0x7b);
    CHECK("PNG files enumerated",SendDlgItemMessageW(w,SC_PANEL_IMAGE,CB_GETCOUNT,0,0)>=5);
    int file=(int)SendDlgItemMessageW(w,SC_PANEL_IMAGE,CB_FINDSTRINGEXACT,(WPARAM)-1,(LPARAM)L"diamond_ice.png");
    SendDlgItemMessageW(w,SC_PANEL_IMAGE,CB_SETCURSEL,file,0);command(w,SC_PANEL_IMAGE,CBN_SELCHANGE);
    CHECK("image selector switches to PNG mode",current.style==CROSSHAIR_IMAGE&&!wcscmp(current.image_file,L"diamond_ice.png"));
    command(w,IDOK,BN_CLICKED);CrosshairSettings loaded;
    CHECK("save button writes a readable file",saves==1&&crosshair_load_settings(save_path,&loaded));
    CHECK("saved changes survive reload",loaded.menu_vk==0x7b&&loaded.size==25.5f&&!loaded.enabled&&loaded.style==CROSSHAIR_IMAGE&&!wcscmp(loaded.message_menu_closed,current.message_menu_closed));
    CHECK("save keeps panel open",crosshair_panel_visible());
    SendMessageW(w,WM_CLOSE,0,0);CHECK("title-bar close emits close notice",!crosshair_panel_visible()&&closes==1);
    crosshair_panel_toggle(NULL);command(w,IDCANCEL,BN_CLICKED);CHECK("close button emits one close notice",closes==2&&opens==2&&!crosshair_panel_visible());
    crosshair_panel_toggle(NULL);crosshair_panel_toggle(NULL);CHECK("toggle opens and closes the same panel",closes==3&&opens==3);
    crosshair_panel_toggle(NULL);MSG escape={0};escape.hwnd=GetDlgItem(w,SC_PANEL_STYLE);escape.message=WM_KEYDOWN;escape.wParam=VK_ESCAPE;crosshair_panel_message(&escape);
    CHECK("Escape closes while a control owns focus",!crosshair_panel_visible()&&closes==4);
    crosshair_panel_toggle(NULL);command(w,SC_PANEL_RESET,BN_CLICKED);CHECK("reset restores default F9 and appearance",current.menu_vk==0x78&&current.size==14&&current.style==CROSSHAIR_CROSS);
    CHECK("glass theme removes classic frame",!(GetWindowLongPtrW(w,GWL_STYLE)&WS_CAPTION));
    HRGN region=CreateRectRgn(0,0,0,0);CHECK("glass theme has separate rounded header and body",GetWindowRgn(w,region)!=ERROR);DeleteObject(region);
    CHECK("reference navigation icons exist",GetDlgItem(w,500)&&GetDlgItem(w,505));
    SendDlgItemMessageW(w,524,BM_CLICK,0,0);CHECK("colored preset selects actual crosshair",current.style==CROSSHAIR_DIAMOND);
    current.offset_x=81;current.offset_y=-39;crosshair_panel_sync();SendDlgItemMessageW(w,541,BM_CLICK,0,0);
    CHECK("center button resets offsets",current.offset_x==0&&current.offset_y==0);
    HWND range=GetDlgItem(w,SC_PANEL_SLIDER+1);RECT rr;GetClientRect(range,&rr);
    SendMessageW(range,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(rr.right-3,rr.bottom/2));
    SendMessageW(range,WM_LBUTTONUP,0,MAKELPARAM(rr.right-3,rr.bottom/2));
    CHECK("custom slider pointer updates value",current.gap==100);
    SendDlgItemMessageW(w,540,BM_CLICK,0,0);CHECK("outline toggle switches outline off",current.outline==0);
    SendDlgItemMessageW(w,540,BM_CLICK,0,0);CHECK("outline toggle restores its width",current.outline>=1);
    SendDlgItemMessageW(w,504,BM_CLICK,0,0);CHECK("navigation focuses matching settings section",GetFocus()==GetDlgItem(w,SC_PANEL_KEY+1));
    command(w,SC_PANEL_RESET,BN_CLICKED);
#ifdef SC_PANEL_EXPORT
    if(argc==3)CHECK("export design preview from runtime vector scene",crosshair_panel_export_preview(argv[2]));
#endif
    SendMessageW(w,WM_CLOSE,0,0);DeleteFileW(save_path);
    return failures?1:0;
}
