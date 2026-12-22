#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include "renderer.h"
#include "settings_io.h"
static CrosshairSettings settings;
static HFONT font;
static HWND host;
static wchar_t last_notice[512]=L"尚未操作。按 F9 打开设置面板。";
static LRESULT CALLBACK host_proc(HWND w,UINT m,WPARAM a,LPARAM b){
    if(m==WM_CREATE){SetTimer(w,1,25,NULL);return 0;}
    if(m==WM_TIMER){
        if(crosshair_renderer_take_settings(&settings)){InvalidateRect(w,NULL,TRUE);}
        crosshair_renderer_publish(&settings,settings.enabled,1);
        wchar_t notice[512];while(crosshair_renderer_next_notice(notice,512)){
            wcscpy(last_notice,notice);wprintf(L"PANEL_EVENT %ls\n",notice);fflush(stdout);InvalidateRect(w,NULL,TRUE);
        }
        return 0;
    }
    if(m==WM_PAINT){PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);RECT r;GetClientRect(w,&r);HBRUSH bg=CreateSolidBrush(RGB(27,36,48));FillRect(dc,&r,bg);DeleteObject(bg);
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(219,232,244));SelectObject(dc,font);
        RECT title={30,30,r.right-30,120};DrawTextW(dc,L"屏幕准星设置面板 · 独立测试宿主\n按 F9 打开／关闭面板。此窗口不包含游戏。",-1,&title,DT_LEFT|DT_WORDBREAK);
        RECT info={30,r.bottom-100,r.right-30,r.bottom-20};DrawTextW(dc,last_notice,-1,&info,DT_LEFT|DT_WORDBREAK);EndPaint(w,&ps);return 0;
    }
    if(m==WM_DESTROY){PostQuitMessage(0);return 0;}
    return DefWindowProcW(w,m,a,b);
}
int wmain(void){
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HINSTANCE module=GetModuleHandleW(NULL);crosshair_defaults(&settings);
    font=CreateFontW(-22,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    WNDCLASSW wc={0};wc.hInstance=module;wc.lpfnWndProc=host_proc;wc.hCursor=LoadCursorW(NULL,MAKEINTRESOURCEW(32512));wc.lpszClassName=L"ScreenCrosshairDemoHost";RegisterClassW(&wc);
    host=CreateWindowExW(0,wc.lpszClassName,L"ScreenCrosshair · 独立设置面板测试",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1120,880,NULL,NULL,module,NULL);
    if(!host)return 1;crosshair_renderer_publish(&settings,1,1);crosshair_renderer_start(module);ShowWindow(host,SW_SHOWNORMAL);
    MSG msg;while(GetMessageW(&msg,NULL,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}return 0;
}
