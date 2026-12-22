#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include "renderer.h"
#include "panel.h"
#include "settings_io.h"
static HWND host;
static CrosshairSettings current;
static int failures,phase,opens,closes,saved,applied;
static ULONGLONG deadline;
#define CHECK(name,expr) do{if(expr)printf("PASS %s\n",name);else{printf("FAIL %s\n",name);++failures;}}while(0)
static void key_message(HWND window,int key){PostMessageW(window,WM_KEYDOWN,key,0);PostMessageW(window,WM_KEYUP,key,(LPARAM)(1ULL<<31));}
static LRESULT CALLBACK host_proc(HWND w,UINT m,WPARAM a,LPARAM b){
    if(m==WM_CREATE){SetTimer(w,1,20,NULL);return 0;}
    if(m==WM_TIMER){
        if(crosshair_renderer_take_settings(&current))++applied;
        crosshair_renderer_publish(&current,current.enabled,1);
        wchar_t notice[512];while(crosshair_renderer_next_notice(notice,512)){
            if(!wcscmp(notice,current.message_menu_open))++opens;
            if(!wcscmp(notice,current.message_menu_closed))++closes;
            if(!wcscmp(notice,L"[准星] 设置已保存"))++saved;
        }
        if(GetTickCount64()<deadline)return 0;deadline=GetTickCount64()+400;
        switch(phase++){
        case 0:SetForegroundWindow(w);key_message(w,VK_F9);break;
        case 1:{
            CHECK("queued F9 opens panel through window-thread message hook",crosshair_panel_visible()&&opens==1);
            HWND panel=crosshair_panel_window();
            SendDlgItemMessageW(panel,SC_PANEL_STYLE,CB_SETCURSEL,CROSSHAIR_RING,0);
            SendMessageW(panel,WM_COMMAND,MAKEWPARAM(SC_PANEL_STYLE,CBN_SELCHANGE),(LPARAM)GetDlgItem(panel,SC_PANEL_STYLE));
            break;}
        case 2:{
            CHECK("panel edits reach the renderer-game settings bridge",applied>0&&current.style==CROSSHAIR_RING);
            HWND panel=crosshair_panel_window();SendMessageW(panel,WM_COMMAND,MAKEWPARAM(IDOK,BN_CLICKED),0);break;}
        case 3:{
            CHECK("save event reaches local notification queue",saved==1);
            wchar_t path[32768];GetModuleFileNameW(NULL,path,32768);wchar_t *dot=wcsrchr(path,L'.');if(dot)wcscpy(dot,L".ini");
            CrosshairSettings loaded;
            CHECK("panel saved renderer state to disk",crosshair_load_settings(path,&loaded)&&loaded.style==CROSSHAIR_RING&&loaded.menu_vk==VK_F9);
            DeleteFileW(path);
            key_message(GetDlgItem(crosshair_panel_window(),SC_PANEL_STYLE),VK_F9);break;}
        case 4:
            CHECK("F9 closes when a panel control owns focus",!crosshair_panel_visible()&&closes==1);
            SetForegroundWindow(w);key_message(w,VK_F9);break;
        case 5:{
            CHECK("F9 reopens the existing panel",crosshair_panel_visible()&&opens==2);
            HWND panel=crosshair_panel_window();SendDlgItemMessageW(panel,SC_PANEL_MENU_CHAT,BM_CLICK,0,0);break;}
        case 6:
            CHECK("menu-notification checkbox reaches live state",!current.menu_chat);
            key_message(GetDlgItem(crosshair_panel_window(),SC_PANEL_STYLE),VK_F9);break;
        case 7:
            CHECK("menu notification switch suppresses close event",!crosshair_panel_visible()&&closes==1);
            // A late game publication cannot overwrite an unconsumed UI edit.
            crosshair_panel_toggle(w);break;
        case 8:{
            HWND panel=crosshair_panel_window();SendDlgItemMessageW(panel,SC_PANEL_DOT,BM_CLICK,0,0);
            CrosshairSettings stale=current;crosshair_renderer_publish(&stale,stale.enabled,1);
            CrosshairSettings edit;int received=crosshair_renderer_take_settings(&edit);
            CHECK("unconsumed UI edits survive stale game publications",received&&edit.show_dot!=stale.show_dot);
            if(received)current=edit;SendMessageW(panel,WM_CLOSE,0,0);break;}
        default:DestroyWindow(w);break;
        }
        fflush(stdout);return 0;
    }
    if(m==WM_DESTROY){PostQuitMessage(0);return 0;}
    return DefWindowProcW(w,m,a,b);
}
int wmain(void){
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HINSTANCE module=GetModuleHandleW(NULL);crosshair_defaults(&current);
    WNDCLASSW wc={0};wc.hInstance=module;wc.lpfnWndProc=host_proc;wc.lpszClassName=L"ScreenCrosshairRendererTests";RegisterClassW(&wc);
    host=CreateWindowExW(0,wc.lpszClassName,L"ScreenCrosshair regression host",WS_OVERLAPPEDWINDOW,0,0,1024,850,NULL,NULL,module,NULL);
    if(!host)return 2;ShowWindow(host,SW_SHOWNORMAL);deadline=GetTickCount64()+600;
    crosshair_renderer_publish(&current,1,1);crosshair_renderer_start(module);
    MSG msg;while(GetMessageW(&msg,NULL,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    return failures?1:0;
}
