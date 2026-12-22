#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <stdio.h>
#include <cstring>
#include "ui_d3d11.h"
#include "settings_io.h"
#include "MinHook.h"
#include "MinHook.h"
static CrosshairSettings state;
static HWND window_handle;
static IDXGISwapChain *chain;
static ID3D11Device *device;
static ID3D11DeviceContext *context;
static ID3D11RenderTargetView *target;
static bool running=true;
static bool demo_ui_opened=false;
static HANDLE log_file=INVALID_HANDLE_VALUE;
static void read_state(CrosshairSettings *out){*out=state;}
static void commit_state(const CrosshairSettings *settings){state=*settings;}
static int save_state(const CrosshairSettings *settings){wchar_t path[MAX_PATH];GetTempPathW(MAX_PATH,path);wcscat_s(path,L"HunterLinkDemo.ini");return crosshair_save_settings(path,settings);}
static void notify(int event){printf("HunterLink UI event %d\n",event);char msg[80];int len=snprintf(msg,sizeof(msg),"event %d\r\n",event);if(log_file!=INVALID_HANDLE_VALUE){DWORD n;WriteFile(log_file,msg,(DWORD)len,&n,nullptr);FlushFileBuffers(log_file);}}
static void log_text(const char *text){printf("%s\n",text);if(log_file!=INVALID_HANDLE_VALUE){DWORD n;WriteFile(log_file,text,(DWORD)strlen(text),&n,nullptr);WriteFile(log_file,"\r\n",2,&n,nullptr);FlushFileBuffers(log_file);}}
static LRESULT CALLBACK wndproc(HWND window,UINT message,WPARAM wparam,LPARAM lparam){
    if(message==WM_SIZE&&chain&&wparam!=SIZE_MINIMIZED){if(target){target->Release();target=nullptr;}context->OMSetRenderTargets(0,nullptr,nullptr);chain->ResizeBuffers(0,LOWORD(lparam),HIWORD(lparam),DXGI_FORMAT_UNKNOWN,0);ID3D11Texture2D *buffer=nullptr;if(SUCCEEDED(chain->GetBuffer(0,IID_PPV_ARGS(&buffer)))){device->CreateRenderTargetView(buffer,nullptr,&target);buffer->Release();}}
    if(message==WM_DESTROY){running=false;PostQuitMessage(0);return 0;}
    return DefWindowProcW(window,message,wparam,lparam);
}
int main(){
    HINSTANCE instance=GetModuleHandleW(nullptr);
    wchar_t log_path[MAX_PATH];GetTempPathW(MAX_PATH,log_path);wcscat_s(log_path,MAX_PATH,L"HunterLink-demo.log");log_file=CreateFileW(log_path,GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    log_text("Demo startup.");crosshair_defaults(&state);state.enabled=1;state.facing.enabled=1;state.platform.theme=PLATFORM_THEME_PORCELAIN;state.platform.panel_width=1040;state.platform.panel_height=760;
    WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=wndproc;wc.lpszClassName=L"HunterLinkDemoHost";wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));RegisterClassW(&wc);
    window_handle=CreateWindowW(wc.lpszClassName,L"HUNTERLINK / DX11 PLATFORM TEST HOST",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1440,1000,nullptr,nullptr,instance,nullptr);if(!window_handle)return 2;
    DXGI_SWAP_CHAIN_DESC desc{};desc.BufferCount=2;desc.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.OutputWindow=window_handle;desc.SampleDesc.Count=1;desc.Windowed=TRUE;desc.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
    D3D_FEATURE_LEVEL level;D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_0,D3D_FEATURE_LEVEL_10_1,D3D_FEATURE_LEVEL_10_0};
    if(FAILED(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,3,D3D11_SDK_VERSION,&desc,&chain,&device,&level,&context)))return 3;
    ID3D11Texture2D *buffer=nullptr;chain->GetBuffer(0,IID_PPV_ARGS(&buffer));device->CreateRenderTargetView(buffer,nullptr,&target);buffer->Release();
    MH_STATUS minhook=MH_Initialize();char mhmsg[64];snprintf(mhmsg,sizeof(mhmsg),"MinHook status %d.",(int)minhook);log_text(mhmsg);HunterLinkUiApi api={read_state,commit_state,save_state,notify,log_text};if(!hunterlink_ui_start(instance,&api))return 4;
    ShowWindow(window_handle,SW_SHOW);MSG message{};
    while(running){while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}if(!target)continue;float bg[]={.34f,.45f,.53f,1};context->OMSetRenderTargets(1,&target,nullptr);context->ClearRenderTargetView(target,bg);chain->Present(1,0);if(!demo_ui_opened){hunterlink_ui_set_visible(1);demo_ui_opened=true;}}
    if(target)target->Release();if(context)context->Release();if(device)device->Release();if(chain)chain->Release();return 0;
}
