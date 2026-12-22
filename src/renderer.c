#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <propidl.h>
#include <gdiplus.h>
#include <math.h>
#include <wchar.h>
#include "renderer.h"
#include "panel.h"
#include "settings_io.h"

static SRWLOCK state_lock=SRWLOCK_INIT;
static CrosshairSettings snapshot;
static int enabled,player_ready,settings_pending;
static wchar_t settings_path[32768];
typedef struct { wchar_t text[CROSSHAIR_TEXT_MAX]; ULONGLONG expires; } Notice;
static Notice notices[32];
static size_t notice_head,notice_count;
static volatile LONG started;
static volatile LONG reload_pending,menu_virtual_key=VK_F9,menu_requests;
static HHOOK menu_hook;
static DWORD menu_hook_thread;
static HMODULE plugin_module;
static HWND game_window,overlay;
static wchar_t plugin_dir[32768],loaded_path[32768];
static HDC surface;
static HBITMAP bitmap,old_bitmap;
static void *surface_pixels;
static GpBitmap *canvas;
static int surface_w,surface_h;
static GpImage *image;
static ULONG_PTR gdiplus_token;

static void panel_read(CrosshairSettings *out){AcquireSRWLockShared(&state_lock);*out=snapshot;ReleaseSRWLockShared(&state_lock);}
static void panel_change(const CrosshairSettings *s){AcquireSRWLockExclusive(&state_lock);snapshot=*s;enabled=s->enabled;settings_pending=1;ReleaseSRWLockExclusive(&state_lock);}
void crosshair_renderer_publish(const CrosshairSettings *s,int on,int ready){AcquireSRWLockExclusive(&state_lock);if(!settings_pending){snapshot=*s;snapshot.enabled=on;enabled=on;}player_ready=ready;ReleaseSRWLockExclusive(&state_lock);}
int crosshair_renderer_take_settings(CrosshairSettings *out){AcquireSRWLockExclusive(&state_lock);int pending=settings_pending;if(pending){*out=snapshot;settings_pending=0;}ReleaseSRWLockExclusive(&state_lock);return pending;}
static int panel_save(const CrosshairSettings *s){return crosshair_save_settings(settings_path,s);}
static void panel_event(int event){
    AcquireSRWLockExclusive(&state_lock);
    const wchar_t *text=NULL;
    if(snapshot.chat_enabled){switch(event){
        case SC_EVENT_MENU_OPEN:if(snapshot.menu_chat)text=snapshot.message_menu_open;break;
        case SC_EVENT_MENU_CLOSED:if(snapshot.menu_chat)text=snapshot.message_menu_closed;break;
        case SC_EVENT_IMAGE_ERROR:text=snapshot.message_image_error;break;
        case SC_EVENT_ENABLED:text=snapshot.message_on;break;
        case SC_EVENT_DISABLED:text=snapshot.message_off;break;
        case SC_EVENT_SAVED:text=L"[准星] 设置已保存";break;
    }}
    if(text&&*text){if(notice_count==32){notice_head=(notice_head+1)%32;--notice_count;}Notice *n=&notices[(notice_head+notice_count++)%32];wcsncpy(n->text,text,CROSSHAIR_TEXT_MAX-1);n->text[CROSSHAIR_TEXT_MAX-1]=0;n->expires=GetTickCount64()+30000;}
    ReleaseSRWLockExclusive(&state_lock);
}
int crosshair_renderer_next_notice(wchar_t *out,size_t capacity){
    AcquireSRWLockExclusive(&state_lock);ULONGLONG now=GetTickCount64();int available=0;
    while(notice_count&&notices[notice_head].expires<now){notice_head=(notice_head+1)%32;--notice_count;}
    if(notice_count&&capacity){wcsncpy(out,notices[notice_head].text,capacity-1);out[capacity-1]=0;notice_head=(notice_head+1)%32;--notice_count;available=1;}
    ReleaseSRWLockExclusive(&state_lock);return available;
}
void crosshair_renderer_reload_image(void){InterlockedExchange(&reload_pending,1);}
static ARGB color(const CrosshairSettings *s,float alpha){float a=alpha*s->opacity;if(a<0)a=0;if(a>1)a=1;return ((DWORD)(a*255)<<24)|((DWORD)(s->color[0]*255)<<16)|((DWORD)(s->color[1]*255)<<8)|(DWORD)(s->color[2]*255);}
static void ensure_surface(int w,int h){if(bitmap&&canvas&&w==surface_w&&h==surface_h)return;if(canvas){GdipDisposeImage((GpImage*)canvas);canvas=NULL;}if(old_bitmap&&surface)SelectObject(surface,old_bitmap);if(bitmap)DeleteObject(bitmap);if(surface)DeleteDC(surface);surface=NULL;bitmap=NULL;old_bitmap=NULL;surface_pixels=NULL;BITMAPINFO i={0};i.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);i.bmiHeader.biWidth=w;i.bmiHeader.biHeight=-h;i.bmiHeader.biPlanes=1;i.bmiHeader.biBitCount=32;i.bmiHeader.biCompression=BI_RGB;HDC screen=GetDC(NULL);surface=CreateCompatibleDC(screen);bitmap=CreateDIBSection(screen,&i,DIB_RGB_COLORS,&surface_pixels,NULL,0);if(bitmap&&surface){old_bitmap=SelectObject(surface,bitmap);if(GdipCreateBitmapFromScan0(w,h,w*4,PixelFormat32bppPARGB,(BYTE*)surface_pixels,&canvas)!=0)canvas=NULL;}ReleaseDC(NULL,screen);surface_w=w;surface_h=h;}
static void use_texture(const CrosshairSettings *s){
    if(s->style!=CROSSHAIR_IMAGE)return;
    wchar_t path[32768];swprintf(path,32768,L"%ls\\textures\\%ls",plugin_dir,s->image_file);
    int reload=InterlockedExchange(&reload_pending,0)!=0;
    if(!reload&&!_wcsicmp(loaded_path,path))return;
    if(image){GdipDisposeImage(image);image=NULL;}
    wcsncpy(loaded_path,path,32767);loaded_path[32767]=0;
    GpImage *source=NULL;GpBitmap *decoded=NULL;GpGraphics *graphics=NULL;UINT iw=0,ih=0;
    if(GdipLoadImageFromFile(path,&source)==Ok){
        GdipGetImageWidth(source,&iw);GdipGetImageHeight(source,&ih);
        if(iw&&ih&&iw<=4096&&ih<=4096&&(uint64_t)iw*ih<=16777216 &&
            GdipCreateBitmapFromScan0((int)iw,(int)ih,0,PixelFormat32bppPARGB,NULL,&decoded)==Ok &&
            GdipGetImageGraphicsContext((GpImage*)decoded,&graphics)==Ok){
            GdipSetCompositingMode(graphics,CompositingModeSourceCopy);
            if(GdipDrawImageI(graphics,source,0,0)==Ok)image=(GpImage*)decoded;
        }
    }
    if(graphics)GdipDeleteGraphics(graphics);
    if(decoded&&(GpImage*)decoded!=image)GdipDisposeImage((GpImage*)decoded);
    if(source)GdipDisposeImage(source);
    if(!image)panel_event(SC_EVENT_IMAGE_ERROR);
}
static void line(GpGraphics *g,GpPen *p,float a,float b,float c,float d){GdipDrawLine(g,p,a,b,c,d);}
static void circle_fill(GpGraphics *g,GpBrush *b,float x,float y,float r){GdipFillEllipse(g,b,x-r,y-r,r*2,r*2);}
static void paint(GpGraphics *g,const CrosshairSettings *s,int w,int h){float x=w*.5f+s->offset_x,y=h*.5f+s->offset_y,r=s->size,t=s->thickness,gap=s->gap;GpPen *edge=NULL,*ink=NULL;GpSolidFill *fill=NULL;GpBrush *brush;GdipCreatePen1(((DWORD)(221*s->opacity))<<24,t+s->outline*2,UnitPixel,&edge);GdipCreatePen1(color(s,1),t,UnitPixel,&ink);GdipSetPenStartCap(edge,LineCapRound);GdipSetPenEndCap(edge,LineCapRound);GdipSetPenStartCap(ink,LineCapRound);GdipSetPenEndCap(ink,LineCapRound);GdipCreateSolidFill(color(s,1),&fill);brush=(GpBrush*)fill;
if(s->style==CROSSHAIR_IMAGE){use_texture(s);if(image){UINT iw=0,ih=0;GdipGetImageWidth(image,&iw);GdipGetImageHeight(image,&ih);if(iw&&ih){
    float dw=s->image_width,dh=dw*(float)ih/(float)iw,a=s->image_rotation*0.01745329252f,c=cosf(a),sn=sinf(a);
    float px[3]={-dw*s->image_anchor_x,dw*(1-s->image_anchor_x),-dw*s->image_anchor_x};
    float py[3]={-dh*s->image_anchor_y,-dh*s->image_anchor_y,dh*(1-s->image_anchor_y)};
    GpPointF points[3];for(int i=0;i<3;++i){points[i].X=x+px[i]*c-py[i]*sn;points[i].Y=y+px[i]*sn+py[i]*c;}
    ColorMatrix cm={{{1,0,0,0,0},{0,1,0,0,0},{0,0,1,0,0},{0,0,0,s->opacity,0},{0,0,0,0,1}}};GpImageAttributes *attrs=NULL;
    GdipCreateImageAttributes(&attrs);GdipSetImageAttributesColorMatrix(attrs,ColorAdjustTypeBitmap,TRUE,&cm,NULL,ColorMatrixFlagsDefault);
    GdipDrawImagePointsRect(g,image,points,3,0,0,(float)iw,(float)ih,UnitPixel,attrs,NULL,NULL);GdipDisposeImageAttributes(attrs);goto done;
}}}

int style=s->style==CROSSHAIR_IMAGE?CROSSHAIR_CROSS:s->style;
if(style==CROSSHAIR_DOT)circle_fill(g,brush,x,y,s->size*.28f);
else if(style==CROSSHAIR_RING){GdipDrawEllipse(g,edge,x-r-s->outline,y-r-s->outline,2*r+2*s->outline,2*r+2*s->outline);GdipDrawEllipse(g,ink,x-r,y-r,2*r,2*r);}
else if(style==CROSSHAIR_BRACKETS){float c=r*.46f;for(int sx=-1;sx<=1;sx+=2)for(int sy=-1;sy<=1;sy+=2){float a=x+sx*r,b=y+sy*r;line(g,edge,a,b,a-sx*c,b);line(g,edge,a,b,a,b-sy*c);line(g,ink,a,b,a-sx*c,b);line(g,ink,a,b,a,b-sy*c);}}
else if(style==CROSSHAIR_DIAMOND){GpPointF p[5]={{x,y-r},{x+r,y},{x,y+r},{x-r,y},{x,y-r}};GdipDrawLines(g,edge,p,5);GdipDrawLines(g,ink,p,5);}
else{float d=style==CROSSHAIR_HUNTER?gap*.6f:gap;line(g,edge,x-r,y,x-d,y);line(g,edge,x+d,y,x+r,y);line(g,edge,x,y-r,x,y-d);line(g,edge,x,y+d,x,y+r);line(g,ink,x-r,y,x-d,y);line(g,ink,x+d,y,x+r,y);line(g,ink,x,y-r,x,y-d);line(g,ink,x,y+d,x,y+r);if(style==CROSSHAIR_HUNTER)for(int i=0;i<8;i++){float a=i*.7853982f;line(g,edge,x+cosf(a)*(r+3),y+sinf(a)*(r+3),x+cosf(a)*(r+8),y+sinf(a)*(r+8));line(g,ink,x+cosf(a)*(r+3),y+sinf(a)*(r+3),x+cosf(a)*(r+8),y+sinf(a)*(r+8));}}
if(s->show_dot&&style!=CROSSHAIR_DOT)circle_fill(g,brush,x,y,2);
done:GdipDeleteBrush((GpBrush*)fill);GdipDeletePen(ink);GdipDeletePen(edge);}
static LRESULT CALLBACK wndproc(HWND w,UINT m,WPARAM a,LPARAM b){if(m==WM_NCHITTEST)return HTTRANSPARENT;if(m==WM_MOUSEACTIVATE)return MA_NOACTIVATE;if(m==WM_ERASEBKGND)return 1;return DefWindowProcW(w,m,a,b);}
static BOOL CALLBACK find_game_window(HWND w,LPARAM ignored){
    (void)ignored;DWORD pid=0;GetWindowThreadProcessId(w,&pid);
    if(w==overlay||w==crosshair_panel_window())return TRUE;
    if(pid==GetCurrentProcessId()&&IsWindowVisible(w)&&!GetWindow(w,GW_OWNER)){game_window=w;return FALSE;}
    return TRUE;
}
static void hide(void){if(overlay)ShowWindow(overlay,SW_HIDE);}
static void render_frame(const CrosshairSettings *s,int on,int ready){if(!game_window||!IsWindow(game_window)){game_window=NULL;EnumWindows(find_game_window,0);}if(!game_window||IsIconic(game_window)){hide();return;}DWORD pid=0;HWND fg=GetForegroundWindow();if(fg)GetWindowThreadProcessId(fg,&pid);if(crosshair_panel_visible()||!on||(s->hide_unfocused&&pid!=GetCurrentProcessId())||(s->hide_without_player&&!ready)){hide();return;}RECT rect;if(!GetClientRect(game_window,&rect))return;POINT origin={0,0};ClientToScreen(game_window,&origin);int gw=rect.right,gh=rect.bottom;if(gw<1||gh<1||gw>12000||gh>12000)return;use_texture(s);float rx=s->size+16,ry=s->size+16;if(s->style==CROSSHAIR_IMAGE&&image){UINT iw=0,ih=0;GdipGetImageWidth(image,&iw);GdipGetImageHeight(image,&ih);if(iw&&ih){float dw=s->image_width,dh=dw*(float)ih/(float)iw;float ax=fmaxf(s->image_anchor_x,1-s->image_anchor_x),ay=fmaxf(s->image_anchor_y,1-s->image_anchor_y),radius=hypotf(dw*ax,dh*ay)+12;rx=fmaxf(rx,radius);ry=fmaxf(ry,radius);}}int w=(int)ceilf(rx*2),h=(int)ceilf(ry*2);if(w<64)w=64;if(h<64)h=64;if(!overlay){WNDCLASSW c={0};c.lpfnWndProc=wndproc;c.hInstance=plugin_module;c.lpszClassName=L"MHWCrosshairOverlay";RegisterClassW(&c);overlay=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,c.lpszClassName,L"",WS_POPUP,0,0,w,h,0,0,plugin_module,0);if(!overlay)return;}ensure_surface(w,h);if(!surface||!bitmap||!canvas)return;GpGraphics *g=NULL;if(GdipGetImageGraphicsContext((GpImage*)canvas,&g))return;GdipSetSmoothingMode(g,SmoothingModeAntiAlias);GdipSetPixelOffsetMode(g,PixelOffsetModeHalf);GdipGraphicsClear(g,0);CrosshairSettings centered=*s;centered.offset_x=centered.offset_y=0;paint(g,&centered,w,h);GdipDeleteGraphics(g);POINT pos={origin.x+gw/2-w/2+(int)lroundf(s->offset_x),origin.y+gh/2-h/2+(int)lroundf(s->offset_y)},src={0,0};SIZE size={w,h};BLENDFUNCTION alpha={AC_SRC_OVER,0,255,AC_SRC_ALPHA};HDC screen=GetDC(NULL);UpdateLayeredWindow(overlay,screen,&pos,&size,surface,&src,0,&alpha,ULW_ALPHA);ReleaseDC(NULL,screen);SetWindowPos(overlay,HWND_TOPMOST,pos.x,pos.y,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW);}
static void preview(HDC dc,const RECT *rect,const CrosshairSettings *s){
    GpGraphics *g=NULL;if(GdipCreateFromHDC(dc,&g)!=Ok)return;
    CrosshairSettings centered=*s;centered.offset_x=centered.offset_y=0;
    GdipSetSmoothingMode(g,SmoothingModeAntiAlias);GdipSetPixelOffsetMode(g,PixelOffsetModeHalf);
    paint(g,&centered,rect->right-rect->left,rect->bottom-rect->top);
    GdipDeleteGraphics(g);
}
static LRESULT CALLBACK menu_keyboard(int code,WPARAM wp,LPARAM lp){
    if(code>=0 && wp==PM_REMOVE){const MSG *msg=(const MSG*)lp;
        if((msg->message==WM_KEYDOWN||msg->message==WM_SYSKEYDOWN) &&
            msg->wParam==(WPARAM)InterlockedCompareExchange(&menu_virtual_key,0,0) && !(msg->lParam&(1L<<30))){
            DWORD pid=0;HWND active=GetForegroundWindow();if(active)GetWindowThreadProcessId(active,&pid);
            if(pid==GetCurrentProcessId())InterlockedIncrement(&menu_requests);
        }
    }
    return CallNextHookEx(NULL,code,wp,lp);
}
static DWORD WINAPI render_thread(void *unused){
    (void)unused;SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
    GdiplusStartupInput input={0};input.GdiplusVersion=1;
    if(GdiplusStartup(&gdiplus_token,&input,NULL)!=Ok)return 0;
    wchar_t folder[32768];swprintf(folder,32768,L"%ls\\textures",plugin_dir);
    CrosshairPanelApi api={panel_read,panel_change,panel_save,panel_event,crosshair_renderer_reload_image,preview};
    crosshair_panel_init(plugin_module,folder,&api);
    int was_down=1,last_key=0,had_focus=0;
    for(;;){
        MSG message;while(PeekMessageW(&message,NULL,0,0,PM_REMOVE)){
            if(message.message==WM_QUIT)return 0;
            if(crosshair_panel_visible() && (message.message==WM_KEYDOWN||message.message==WM_SYSKEYDOWN) &&
                message.wParam==(WPARAM)InterlockedCompareExchange(&menu_virtual_key,0,0)){
                if(!(message.lParam&(1L<<30)))crosshair_panel_toggle(game_window);
            }else if(!crosshair_panel_message(&message)){TranslateMessage(&message);DispatchMessageW(&message);}
        }
        CrosshairSettings s;int on,ready;
        AcquireSRWLockShared(&state_lock);s=snapshot;on=enabled;ready=player_ready;ReleaseSRWLockShared(&state_lock);
        if(!game_window||!IsWindow(game_window)){game_window=NULL;EnumWindows(find_game_window,0);}
        DWORD pid=0;HWND foreground=GetForegroundWindow();if(foreground)GetWindowThreadProcessId(foreground,&pid);
        int focused=pid==GetCurrentProcessId(),pressed=s.menu_vk&&(GetAsyncKeyState(s.menu_vk)&0x8000)!=0;
        if(s.menu_vk!=last_key){was_down=pressed;last_key=s.menu_vk;}
        InterlockedExchange(&menu_virtual_key,s.menu_vk);
        DWORD game_thread=game_window?GetWindowThreadProcessId(game_window,NULL):0;
        if(game_thread!=menu_hook_thread){if(menu_hook)UnhookWindowsHookEx(menu_hook);menu_hook=NULL;menu_hook_thread=game_thread;
            if(game_thread)menu_hook=SetWindowsHookExW(WH_GETMESSAGE,menu_keyboard,NULL,game_thread);
        }
        LONG requests=InterlockedExchange(&menu_requests,0);if(requests>16)requests=16;
        for(LONG i=0;i<requests;++i)crosshair_panel_toggle(game_window);
        if(!menu_hook && focused&&had_focus&&pressed&&!was_down)crosshair_panel_toggle(game_window);
        was_down=pressed;had_focus=focused;
        crosshair_panel_sync();render_frame(&s,on,ready);
        MsgWaitForMultipleObjectsEx(0,NULL,16,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }
}
void crosshair_renderer_start(HMODULE module){
    if(InterlockedCompareExchange(&started,1,0))return;
    plugin_module=module;DWORD n=GetModuleFileNameW(module,plugin_dir,32768);
    if(!n||n>=32760)return;
    wcscpy(settings_path,plugin_dir);wchar_t *dot=wcsrchr(settings_path,L'.');if(dot)wcscpy(dot,L".ini");
    wchar_t *slash=wcsrchr(plugin_dir,L'\\');if(slash)*slash=0;
    HANDLE thread=CreateThread(NULL,0,render_thread,NULL,0,NULL);if(thread)CloseHandle(thread);
}
