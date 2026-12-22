#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <objbase.h>
#include <propidl.h>
#include <gdiplus.h>
#include <dwmapi.h>
#include <wchar.h>
#include <stdio.h>
#include <stddef.h>
#include <math.h>
#include "panel.h"

#define DESIGN_W 1282
#define DESIGN_H 1384
#define SC_PANEL_NAV 500
#define SC_PANEL_PRESET 520
#define SC_PANEL_BORDER 540
#define SC_PANEL_CENTER 541
#define LOOK_COMBO 1
#define LOOK_SWITCH 2
#define LOOK_SLIDER 3
#define LOOK_BUTTON 4
#define LOOK_NAV 5
#define LOOK_PRESET 6
#define LOOK_CLOSE 7
#define LOOK_PREVIEW 8
static HINSTANCE instance;
static HWND panel,owner_window;
static HFONT ui_font;
static CrosshairPanelApi callbacks;
static wchar_t textures[32768];
static CrosshairSettings shown;
static float dpi_scale=1,last_outline=1;
static int synchronizing,active_nav,hover_id=-1,pressed_id=-1,glass_enabled;
static wchar_t status_text[512]=L"修改即时预览。点击保存配置后，下次启动时自动恢复。";
static ULONG_PTR graphics_token;
static GpFontFamily *font_family;
static HDC scene_dc;
static HBITMAP scene_bitmap,scene_previous;
static GpBitmap *scene_image;
static void *scene_pixels;
static int scene_width,scene_height,scene_dirty=1;

typedef struct {const wchar_t *name;size_t offset;int min,max;float factor;int x,y,w;const wchar_t *unit;} Slider;
static const Slider sliders[]={
    {L"大小",offsetof(CrosshairSettings,size),4,300,2,222,682,363,L" px"},
    {L"中心间隙",offsetof(CrosshairSettings,gap),0,200,2,222,734,363,L" px"},
    {L"线条宽度",offsetof(CrosshairSettings,thickness),5,160,10,222,844,363,L" px"},
    {L"描边宽度",offsetof(CrosshairSettings,outline),0,80,10,222,892,363,L" px"},
    {L"透明度",offsetof(CrosshairSettings,opacity),5,100,100,918,292,288,L"%"},
    {L"红色",offsetof(CrosshairSettings,color),0,255,255,222,940,363,L""},
    {L"绿色",offsetof(CrosshairSettings,color)+sizeof(float),0,255,255,222,988,363,L""},
    {L"蓝色",offsetof(CrosshairSettings,color)+sizeof(float)*2,0,255,255,222,1036,363,L""},
    {L"图片宽度",offsetof(CrosshairSettings,image_width),4,1024,1,778,530,436,L" px"},
    {L"图片旋转",offsetof(CrosshairSettings,image_rotation),-180,180,1,778,584,436,L"°"},
    {L"锚点 X",offsetof(CrosshairSettings,image_anchor_x),0,100,100,778,638,436,L""},
    {L"锚点 Y",offsetof(CrosshairSettings,image_anchor_y),0,100,100,778,692,436,L""},
    {L"水平偏移",offsetof(CrosshairSettings,offset_x),-10000,10000,1,786,886,237,L" px"},
    {L"垂直偏移",offsetof(CrosshairSettings,offset_y),-10000,10000,1,786,944,237,L" px"}
};
#define SLIDER_COUNT (sizeof(sliders)/sizeof(sliders[0]))
typedef struct {HWND window;WNDPROC original;int id,kind,x,y,w,h;const wchar_t *label;} ControlLook;
static ControlLook looks[96];
static size_t look_count;
static int pixels(float value){return (int)lroundf(value*dpi_scale);}
static void invalidate_scene(void){scene_dirty=1;if(panel)RedrawWindow(panel,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN);}
static void status(const wchar_t *text){wcsncpy(status_text,text,511);status_text[511]=0;SetDlgItemTextW(panel,SC_PANEL_STATUS,text);invalidate_scene();}
static void emit(int event){if(callbacks.event)callbacks.event(event);}
static void rounded(GpGraphics *g,float x,float y,float w,float h,float radius,ARGB fill,ARGB edge,float thickness){
    GpPath *p=NULL;GdipCreatePath(FillModeWinding,&p);float d=radius*2;
    GdipAddPathArc(p,x,y,d,d,180,90);GdipAddPathArc(p,x+w-d,y,d,d,270,90);
    GdipAddPathArc(p,x+w-d,y+h-d,d,d,0,90);GdipAddPathArc(p,x,y+h-d,d,d,90,90);GdipClosePathFigure(p);
    if(fill>>24){GpSolidFill *b=NULL;GdipCreateSolidFill(fill,&b);GdipFillPath(g,(GpBrush*)b,p);GdipDeleteBrush((GpBrush*)b);}
    if(edge>>24){GpPen *pen=NULL;GdipCreatePen1(edge,thickness,UnitPixel,&pen);GdipDrawPath(g,pen,p);GdipDeletePen(pen);}GdipDeletePath(p);
}
static void ellipse(GpGraphics *g,float x,float y,float w,float h,ARGB fill){GpSolidFill *b=NULL;GdipCreateSolidFill(fill,&b);GdipFillEllipse(g,(GpBrush*)b,x,y,w,h);GdipDeleteBrush((GpBrush*)b);}
static void stroke(GpGraphics *g,float x1,float y1,float x2,float y2,ARGB c,float width){GpPen *p=NULL;GdipCreatePen1(c,width,UnitPixel,&p);GdipSetPenStartCap(p,LineCapRound);GdipSetPenEndCap(p,LineCapRound);GdipDrawLine(g,p,x1,y1,x2,y2);GdipDeletePen(p);}
static void text(GpGraphics *g,const wchar_t *value,float x,float y,float w,float h,float size,ARGB color,int align,int bold){
    GpFont *font=NULL;GpStringFormat *fmt=NULL;GpSolidFill *brush=NULL;GpRectF rect={x,y,w,h};
    GdipCreateFont(font_family,size,bold?FontStyleBold:FontStyleRegular,UnitPixel,&font);
    GdipStringFormatGetGenericTypographic(&fmt);GdipSetStringFormatAlign(fmt,(StringAlignment)align);GdipSetStringFormatLineAlign(fmt,StringAlignmentCenter);
    GdipSetStringFormatTrimming(fmt,StringTrimmingEllipsisCharacter);GdipCreateSolidFill(color,&brush);
    GdipDrawString(g,value,-1,font,&rect,fmt,(GpBrush*)brush);GdipDeleteBrush((GpBrush*)brush);GdipDeleteStringFormat(fmt);GdipDeleteFont(font);
}
static void polygon(GpGraphics *g,const GpPointF *p,int count,ARGB fill){GpSolidFill *b=NULL;GdipCreateSolidFill(fill,&b);GdipFillPolygon(g,(GpBrush*)b,p,count,FillModeWinding);GdipDeleteBrush((GpBrush*)b);}
static void icon(GpGraphics *g,int id,float x,float y,ARGB color){
    if(id==0){GpPen *p=NULL;GdipCreatePen1(color,4,UnitPixel,&p);GdipDrawEllipse(g,p,x-11,y-11,22,22);GdipDeletePen(p);stroke(g,x-16,y,x+16,y,color,3.5f);stroke(g,x,y-16,x,y+16,color,3.5f);ellipse(g,x-3,y-3,6,6,color);}
    else if(id==1){for(int i=0;i<3;++i){float yy=y-10+i*10;stroke(g,x-15,yy,x+15,yy,color,3.8f);ellipse(g,x+(i%2?3:-9)-5,yy-5,10,10,color);ellipse(g,x+(i%2?3:-9)-2,yy-2,4,4,0xffeaf0f9);}}
    else if(id==2){ellipse(g,x-15,y-15,30,30,color);text(g,L"i",x-9,y-16,18,34,24,0xfff4f7fc,1,1);}
    else if(id==3){GpPointF a[]={{x-16,y-12},{x-6,y-15},{x-6,y+12},{x-16,y+15}},b[]={{x-3,y-15},{x+6,y-12},{x+6,y+15},{x-3,y+12}},c[]={{x+9,y-12},{x+18,y-15},{x+18,y+12},{x+9,y+15}};polygon(g,a,4,color);polygon(g,b,4,color);polygon(g,c,4,color);}
    else if(id==4){for(int i=0;i<8;++i){float a=i*.785398163f;stroke(g,x+cosf(a)*8,y+sinf(a)*8,x+cosf(a)*14,y+sinf(a)*14,color,8);}ellipse(g,x-12,y-12,24,24,color);ellipse(g,x-5,y-5,10,10,0xffeef2f9);}
    else {GpPointF p[]={{x-18,y},{x-10,y-9},{x,y-13},{x+10,y-9},{x+18,y},{x+10,y+9},{x,y+13},{x-10,y+9}};polygon(g,p,8,color);ellipse(g,x-10,y-10,20,20,0xffeef2f9);ellipse(g,x-5,y-5,10,10,color);}
}

static void draw_control(GpGraphics *g,ControlLook *c){
    float x=(float)c->x,y=(float)c->y,w=(float)c->w,h=(float)c->h;
    int hover=hover_id==c->id,press=pressed_id==c->id;ARGB ink=0xff48505e;
    if(c->kind==LOOK_SWITCH){int on=(int)SendMessageW(c->window,BM_GETCHECK,0,0)==BST_CHECKED;
        rounded(g,x,y,w,h,h*.5f,on?0xff6289c6:0xffb1b8c5,hover?0xaaffffff:0,1.5f);
        ellipse(g,x+(on?w-h+3:3),y+3,h-6,h-6,0xfff8fbff);return;}
    if(c->kind==LOOK_COMBO){wchar_t value[300];GetWindowTextW(c->window,value,300);
        rounded(g,x,y,w,h,14,hover?0xdef3f6fc:0xbbeef2fa,0,0);
        text(g,value,x+14,y+2,w-52,h-4,22,ink,0,0);
        GpPointF p[]={{x+w-33,y+h*.36f},{x+w-13,y+h*.36f},{x+w-23,y+h*.69f}};polygon(g,p,3,0xff3e4857);return;}
    if(c->kind==LOOK_SLIDER){size_t i=(size_t)(c->id-SC_PANEL_SLIDER);const Slider *d=&sliders[i];
        float value=*(float*)((char*)&shown+d->offset),fraction=(value*d->factor-d->min)/(d->max-d->min);fraction=fmaxf(0,fminf(1,fraction));
        rounded(g,x,y,w,h,13,hover?0xe6f1f5fc:0xa8edf1f9,0,0);
        float thumb=x+fraction*(w-15);rounded(g,thumb,y+2,14,h-4,1,0xff6c92cf,0,0);
        wchar_t number[64];float display=value;
        if(i==4)display*=100;if(i>=5&&i<=7)display*=255;
        if(i==10||i==11)swprintf(number,64,L"%.2f",(double)value);
        else if(i==2||i==3)swprintf(number,64,L"%.1f%ls",(double)display,d->unit);
        else swprintf(number,64,L"%.0f%ls",(double)display,d->unit);
        text(g,number,x+w*.3f,y,w*.65f,h,21,0xff4c5668,1,0);return;}
    if(c->kind==LOOK_NAV){int selected=active_nav==c->id-SC_PANEL_NAV;
        if(selected||hover)rounded(g,x,y,w,h,22,selected?0xfff8faff:0x80ffffff,selected?0xffd5dfee:0,2);
        icon(g,c->id-SC_PANEL_NAV,x+w*.5f,y+h*.5f,selected?0xff527bbd:0xff333e4c);return;}
    if(c->kind==LOOK_CLOSE){ellipse(g,x,y,w,h,hover?0xf4ffffff:0xaaffffff);stroke(g,x+18,y+18,x+w-18,y+h-18,0xff59616e,3);stroke(g,x+w-18,y+18,x+18,y+h-18,0xff59616e,3);return;}
    if(c->kind==LOOK_PRESET){int style=c->id-SC_PANEL_PRESET;ARGB colors[]={0xffee6875,0xff568fb7,0xff4e9f75,0xffcc8553,0xff8463b8,0xffd9b650,0xff818a98};
        ellipse(g,x+2,y+8,12,12,colors[style]);text(g,c->label,x+20,y,w-22,h,20,shown.style==style?0xff596a80:0xffadb5c3,0,0);return;}
    if(c->kind==LOOK_PREVIEW){rounded(g,x,y,w,h,18,0x38ffffff,0x70ffffff,1);return;}
    rounded(g,x,y,w,h,14,press?0xffd4e2f5:hover?0xffe1ebfa:0xdcebf1fb,0,0);
    text(g,c->label,x+8,y,w-16,h,21,ink,1,0);
}
static void draw_scene(GpGraphics *g){
    GdipSetSmoothingMode(g,SmoothingModeAntiAlias);GdipSetPixelOffsetMode(g,PixelOffsetModeHalf);GdipSetTextRenderingHint(g,TextRenderingHintAntiAliasGridFit);
    GdipScaleWorldTransform(g,dpi_scale,dpi_scale,MatrixOrderAppend);
    if(!glass_enabled){rounded(g,15,7,1254,111,37,0xffe6edf5,0,0);rounded(g,15,135,1254,1248,48,0xffdfe6ed,0,0);}
    rounded(g,15,7,1254,111,37,glass_enabled?0xe0edf3fc:0xffe8eef6,0xdfffffff,2);
    rounded(g,15,135,1254,1248,48,glass_enabled?0x8cf0f4fa:0xffdfe6ed,0xcfffffff,2);
    rounded(g,37,41,44,44,12,0xff567ebc,0x50ffffff,1);
    stroke(g,48,54,59,65,0xfff4f8ff,2.5f);stroke(g,69,54,59,65,0xfff4f8ff,2.5f);stroke(g,59,65,59,76,0xfff4f8ff,2.5f);
    text(g,L"Crosshair",92,43,155,42,16,0xff435064,0,0);text(g,L"F8–F11",333,44,70,38,16,0xff909bad,0,0);
    text(g,L"准星与显示",55,165,900,38,22,0xff565f6d,0,0);
    ARGB card=glass_enabled?0x9efcfdff:0xeafcfdff;
    rounded(g,46,232,1192,164,29,card,0x60ffffff,1);
    rounded(g,46,416,559,678,29,card,0x60ffffff,1);
    rounded(g,625,416,614,388,29,card,0x60ffffff,1);
    rounded(g,625,823,614,272,29,card,0x60ffffff,1);
    rounded(g,46,1114,1192,245,29,card,0x60ffffff,1);
    text(g,L"全局准星",68,249,400,34,23,0xff4c5562,0,0);
    rounded(g,1009,246,211,39,15,0xcbdcf3e7,0,0);text(g,L"本地配置 · 已连接",1019,248,193,35,21,0xff649b80,1,0);
    text(g,L"样式",76,300,108,39,22,0xff515966,0,0);text(g,L"开启准星",477,300,181,39,22,0xff515966,0,0);text(g,L"透明度",767,300,130,39,22,0xff515966,0,0);
    text(g,L"绘制",68,431,480,36,23,0xff4b5460,0,0);text(g,L"透明图片",647,431,510,36,23,0xff4b5460,0,0);
    text(g,L"启用绘制",78,480,420,40,22,0xff515966,0,0);
    text(g,L"中心点",78,533,165,40,22,0xff515966,0,0);text(g,L"黑色描边",343,533,160,40,22,0xff515966,0,0);
    text(g,L"聊天提示",78,585,165,40,22,0xff515966,0,0);text(g,L"面板提示",343,585,160,40,22,0xff515966,0,0);
    text(g,L"失焦隐藏",78,637,165,40,22,0xff515966,0,0);text(g,L"猎人载入",343,637,160,40,22,0xff515966,0,0);
    for(size_t i=0;i<SLIDER_COUNT;++i){if(i==4)continue;const Slider *d=&sliders[i];float label_x=i<8?78:650;
        text(g,d->name,label_x,(float)d->y, (float)d->x-label_x-12,46,22,0xff555e6a,0,0);}
    stroke(g,68,789,585,789,0x2e7e8b9e,1.5f);rounded(g,68,797,135,39,12,0xafffffff,0,0);text(g,L"线条与颜色",78,799,123,36,21,0xff555f6e,0,0);
    text(g,L"图片文件",650,477,120,46,22,0xff515966,0,0);text(g,L"支持透明背景 PNG",650,748,350,39,20,0xff939eaf,0,0);
    text(g,L"位置与预览",647,837,500,36,23,0xff4b5460,0,0);
    text(g,L"实际像素",1040,1048,175,29,17,0xff969faf,1,0);text(g,L"以游戏客户区中心为基准",650,1006,370,34,19,0xff929daf,0,0);
    text(g,L"快捷键配置",70,1126,670,36,22,0xff8993a2,0,0);
    text(g,L"准星开关",74,1166,120,48,22,0xff515966,0,0);text(g,L"设置面板",435,1166,110,48,22,0xff515966,0,0);
    text(g,L"切换样式",74,1224,120,48,22,0xff515966,0,0);text(g,L"图片模式",435,1224,110,48,22,0xff515966,0,0);
    text(g,L"刷新图片",74,1282,120,48,22,0xff515966,0,0);
    stroke(g,781,1131,781,1341,0x347d899a,1.5f);text(g,L"简要描述",800,1128,400,33,22,0xff929ca9,0,0);
    text(g,status_text,800,1170,408,100,20,0xff8993a4,0,0);
    for(size_t i=0;i<look_count;++i)draw_control(g,&looks[i]);
}
static void ensure_scene(void){
    RECT rect;GetClientRect(panel,&rect);int w=rect.right,h=rect.bottom;
    if(w<1||h<1)return;
    if(w!=scene_width||h!=scene_height){
        if(scene_image){GdipDisposeImage((GpImage*)scene_image);scene_image=NULL;}
        if(scene_previous&&scene_dc)SelectObject(scene_dc,scene_previous);
        if(scene_bitmap)DeleteObject(scene_bitmap);if(scene_dc)DeleteDC(scene_dc);
        scene_dc=NULL;scene_bitmap=NULL;scene_previous=NULL;scene_pixels=NULL;
        BITMAPINFO bi={0};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=w;bi.bmiHeader.biHeight=-h;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
        HDC screen=GetDC(NULL);scene_dc=CreateCompatibleDC(screen);scene_bitmap=CreateDIBSection(screen,&bi,DIB_RGB_COLORS,&scene_pixels,NULL,0);ReleaseDC(NULL,screen);
        if(scene_bitmap){scene_previous=SelectObject(scene_dc,scene_bitmap);GdipCreateBitmapFromScan0(w,h,w*4,PixelFormat32bppPARGB,(BYTE*)scene_pixels,&scene_image);}
        scene_width=w;scene_height=h;scene_dirty=1;
    }
    if(scene_dirty&&scene_image){GpGraphics *g=NULL;if(GdipGetImageGraphicsContext((GpImage*)scene_image,&g)==Ok){GdipGraphicsClear(g,0);draw_scene(g);GdipDeleteGraphics(g);scene_dirty=0;}}
}
static void slider_pointer(ControlLook *look,int x){int index=look->id-SC_PANEL_SLIDER;if(index<0||(size_t)index>=SLIDER_COUNT)return;const Slider *s=&sliders[index];RECT r;GetClientRect(look->window,&r);
    float fraction=(float)(x-pixels(7))/(r.right-pixels(14));fraction=fminf(1,fmaxf(0,fraction));
    int position=(int)lroundf(s->min+fraction*(s->max-s->min));SendMessageW(look->window,TBM_SETPOS,TRUE,position);
    SendMessageW(panel,WM_HSCROLL,TB_THUMBTRACK,(LPARAM)look->window);}
static LRESULT CALLBACK control_proc(HWND w,UINT m,WPARAM a,LPARAM b){
    ControlLook *look=(ControlLook*)GetWindowLongPtrW(w,GWLP_USERDATA);if(!look||!look->original)return DefWindowProcW(w,m,a,b);
    if(m==WM_ERASEBKGND||m==WM_NCPAINT)return 0;
    if(m==WM_PAINT){PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);ensure_scene();RECT r;GetClientRect(w,&r);if(scene_dc)BitBlt(dc,0,0,r.right,r.bottom,scene_dc,pixels((float)look->x),pixels((float)look->y),SRCCOPY);
        if(look->kind==LOOK_PREVIEW&&callbacks.preview){CrosshairSettings s;callbacks.read(&s);callbacks.preview(dc,&r,&s);}EndPaint(w,&ps);return 0;}
    if(m==WM_MOUSEMOVE){if(hover_id!=look->id){hover_id=look->id;TRACKMOUSEEVENT t={sizeof(t),TME_LEAVE,w,0};TrackMouseEvent(&t);invalidate_scene();}
        if(look->kind==LOOK_SLIDER&&GetCapture()==w){slider_pointer(look,GET_X_LPARAM(b));return 0;}}
    if(m==WM_MOUSELEAVE){hover_id=-1;invalidate_scene();}
    if(m==WM_LBUTTONDOWN){pressed_id=look->id;invalidate_scene();if(look->kind==LOOK_SLIDER){SetFocus(w);SetCapture(w);slider_pointer(look,GET_X_LPARAM(b));return 0;}}
    if(m==WM_LBUTTONUP){pressed_id=-1;invalidate_scene();if(look->kind==LOOK_SLIDER&&GetCapture()==w){slider_pointer(look,GET_X_LPARAM(b));ReleaseCapture();return 0;}}
    LRESULT result=CallWindowProcW(look->original,w,m,a,b);
    if(m==BM_SETCHECK||m==CB_SETCURSEL||m==TBM_SETPOS||m==WM_SETFOCUS||m==WM_KILLFOCUS||m==WM_KEYDOWN)invalidate_scene();
    return result;
}
static HWND add_control(const wchar_t *class_name,const wchar_t *caption,DWORD style,int x,int y,int w,int h,int id,int kind){
    DWORD extra=kind==LOOK_COMBO?CBS_OWNERDRAWFIXED|CBS_HASSTRINGS:0;
    HWND c=CreateWindowExW(0,class_name,caption,WS_CHILD|WS_VISIBLE|style|extra,pixels((float)x),pixels((float)y),pixels((float)w),pixels((float)(kind==LOOK_COMBO?h+300:h)),panel,(HMENU)(INT_PTR)id,instance,NULL);
    if(!c)return NULL;SendMessageW(c,WM_SETFONT,(WPARAM)ui_font,TRUE);
    if(kind==LOOK_COMBO){SendMessageW(c,CB_SETITEMHEIGHT,(WPARAM)-1,pixels((float)h-4));SendMessageW(c,CB_SETITEMHEIGHT,0,pixels(42));}
    if(look_count<sizeof(looks)/sizeof(looks[0])){ControlLook *look=&looks[look_count++];*look=(ControlLook){c,NULL,id,kind,x,y,w,h,caption};
        SetWindowLongPtrW(c,GWLP_USERDATA,(LONG_PTR)look);look->original=(WNDPROC)SetWindowLongPtrW(c,GWLP_WNDPROC,(LONG_PTR)control_proc);}
    return c;
}
static void refresh_files(const CrosshairSettings *s){
    HWND combo=GetDlgItem(panel,SC_PANEL_IMAGE);SendMessageW(combo,CB_RESETCONTENT,0,0);
    wchar_t search[32768];swprintf(search,32768,L"%ls\\*.png",textures);
    WIN32_FIND_DATAW data;HANDLE find=FindFirstFileW(search,&data);
    if(find!=INVALID_HANDLE_VALUE){do{if(!(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY))SendMessageW(combo,CB_ADDSTRING,0,(LPARAM)data.cFileName);}while(FindNextFileW(find,&data));FindClose(find);}
    LRESULT selected=SendMessageW(combo,CB_FINDSTRINGEXACT,(WPARAM)-1,(LPARAM)s->image_file);
    if(selected==CB_ERR)selected=SendMessageW(combo,CB_ADDSTRING,0,(LPARAM)s->image_file);
    SendMessageW(combo,CB_SETCURSEL,(WPARAM)selected,0);
}
static void combo_add_key(HWND combo,int vk){wchar_t text[32];if(!crosshair_key_name(vk,text,32))return;LRESULT i=SendMessageW(combo,CB_ADDSTRING,0,(LPARAM)text);SendMessageW(combo,CB_SETITEMDATA,(WPARAM)i,vk);}
static void select_key(HWND combo,int vk){int n=(int)SendMessageW(combo,CB_GETCOUNT,0,0);for(int i=0;i<n;++i)if(SendMessageW(combo,CB_GETITEMDATA,i,0)==vk){SendMessageW(combo,CB_SETCURSEL,i,0);return;}}

static void sync_controls(const CrosshairSettings *s){
    synchronizing=1;shown=*s;if(s->outline>0)last_outline=s->outline;
    SendDlgItemMessageW(panel,SC_PANEL_STYLE,CB_SETCURSEL,s->style,0);
    CheckDlgButton(panel,SC_PANEL_ENABLED,s->enabled?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(panel,542,s->enabled?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(panel,SC_PANEL_DOT,s->show_dot?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(panel,SC_PANEL_BORDER,s->outline>0?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(panel,SC_PANEL_CHAT,s->chat_enabled?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(panel,SC_PANEL_MENU_CHAT,s->menu_chat?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(panel,SC_PANEL_FOCUS,s->hide_unfocused?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(panel,SC_PANEL_PLAYER,s->hide_without_player?BST_CHECKED:BST_UNCHECKED);
    for(size_t i=0;i<SLIDER_COUNT;++i){const Slider *d=&sliders[i];float value=*(const float*)((const char*)s+d->offset);
        SendDlgItemMessageW(panel,SC_PANEL_SLIDER+(int)i,TBM_SETPOS,TRUE,(LPARAM)lroundf(value*d->factor));
        wchar_t value_text[40];swprintf(value_text,40,L"%.2f",(double)value);SetDlgItemTextW(panel,SC_PANEL_VALUE+(int)i,value_text);
    }
    int keys[]={s->toggle_vk,s->menu_vk,s->next_style_vk,s->next_image_vk,s->reload_vk};
    for(int i=0;i<5;++i)select_key(GetDlgItem(panel,SC_PANEL_KEY+i),keys[i]);
    LRESULT file=SendDlgItemMessageW(panel,SC_PANEL_IMAGE,CB_FINDSTRINGEXACT,(WPARAM)-1,(LPARAM)s->image_file);
    if(file==CB_ERR)file=SendDlgItemMessageW(panel,SC_PANEL_IMAGE,CB_ADDSTRING,0,(LPARAM)s->image_file);
    SendDlgItemMessageW(panel,SC_PANEL_IMAGE,CB_SETCURSEL,(WPARAM)file,0);
    synchronizing=0;invalidate_scene();
}
static void changed(CrosshairSettings *s){
    if(!crosshair_validate_keys(s)){status(L"快捷键重复，请选择其他按键。\n修改未应用。");sync_controls(&shown);return;}
    callbacks.change(s);sync_controls(s);status(L"调整已即时应用。\n点击“保存配置”后，\n下次启动时恢复当前设置。");
}
static void close_panel(void){if(panel&&IsWindowVisible(panel)){int active=GetForegroundWindow()==panel;ShowWindow(panel,SW_HIDE);emit(SC_EVENT_MENU_CLOSED);if(owner_window&&active)SetForegroundWindow(owner_window);}}
static void add_switch(const wchar_t *caption,int x,int y,int id){add_control(L"BUTTON",caption,BS_AUTOCHECKBOX|WS_TABSTOP,x,y,59,32,id,LOOK_SWITCH);}
static void create_controls(void){
    const wchar_t *nav_names[]={L"准星",L"绘制参数",L"使用说明",L"位置布局",L"快捷键",L"预览"};
    for(int i=0;i<6;++i)add_control(L"BUTTON",nav_names[i],BS_PUSHBUTTON|WS_TABSTOP,392+i*85,28,68,68,SC_PANEL_NAV+i,LOOK_NAV);
    add_control(L"BUTTON",L"关闭",BS_PUSHBUTTON|WS_TABSTOP,1190,162,50,50,543,LOOK_CLOSE);
    HWND styles=add_control(WC_COMBOBOXW,L"准星样式",CBS_DROPDOWNLIST|WS_TABSTOP|WS_VSCROLL,190,292,260,48,SC_PANEL_STYLE,LOOK_COMBO);
    const wchar_t *names[]={L"极简圆点",L"空心十字",L"圆环准星",L"四角框",L"菱形",L"猎人刻度",L"透明 PNG 图片"};
    for(int i=0;i<CROSSHAIR_STYLE_COUNT;++i)SendMessageW(styles,CB_ADDSTRING,0,(LPARAM)names[i]);
    add_switch(L"开启准星",674,300,SC_PANEL_ENABLED);add_switch(L"启用绘制",516,484,542);
    add_switch(L"中心点",250,536,SC_PANEL_DOT);add_switch(L"黑色描边",516,536,SC_PANEL_BORDER);
    add_switch(L"聊天提示",250,588,SC_PANEL_CHAT);add_switch(L"面板提示",516,588,SC_PANEL_MENU_CHAT);
    add_switch(L"失焦隐藏",250,640,SC_PANEL_FOCUS);add_switch(L"猎人载入后显示",516,640,SC_PANEL_PLAYER);
    const wchar_t *short_names[]={L"圆点",L"十字",L"圆环",L"角框",L"菱形",L"猎人",L"图片"};
    for(int i=0;i<7;++i)add_control(L"BUTTON",short_names[i],BS_PUSHBUTTON|WS_TABSTOP,391+i*78,355,76,30,SC_PANEL_PRESET+i,LOOK_PRESET);
    add_control(WC_COMBOBOXW,L"透明 PNG 图片",CBS_DROPDOWNLIST|WS_TABSTOP|WS_VSCROLL,778,477,436,48,SC_PANEL_IMAGE,LOOK_COMBO);
    add_control(L"BUTTON",L"重新加载",BS_PUSHBUTTON|WS_TABSTOP,1014,747,200,38,SC_PANEL_RELOAD,LOOK_BUTTON);
    for(size_t i=0;i<SLIDER_COUNT;++i){const Slider *d=&sliders[i];
        HWND slider=add_control(TRACKBAR_CLASSW,d->name,WS_TABSTOP|TBS_NOTICKS,d->x,d->y,d->w,46,SC_PANEL_SLIDER+(int)i,LOOK_SLIDER);
        SendMessageW(slider,TBM_SETRANGEMIN,FALSE,d->min);SendMessageW(slider,TBM_SETRANGEMAX,FALSE,d->max);SendMessageW(slider,TBM_SETPAGESIZE,0,(d->max-d->min)/20+1);
        CreateWindowExW(0,L"STATIC",L"",WS_CHILD,0,0,0,0,panel,(HMENU)(INT_PTR)(SC_PANEL_VALUE+(int)i),instance,NULL);
    }
    add_control(L"STATIC",L"准星实际像素预览",SS_OWNERDRAW,1036,881,180,159,SC_PANEL_PREVIEW,LOOK_PREVIEW);
    add_control(L"BUTTON",L"居中",BS_PUSHBUTTON|WS_TABSTOP,650,1048,365,32,SC_PANEL_CENTER,LOOK_BUTTON);
    const wchar_t *actions[]={L"准星开关",L"设置面板",L"切换样式",L"图片模式",L"刷新图片"};
    const int xs[]={198,548,198,548,198},ys[]={1166,1166,1224,1224,1282},ws[]={210,190,210,190,210};
    int special[]={0x2d,0x2e,0x24,0x23,0x21,0x22,0x13,0};
    for(int i=0;i<5;++i){HWND combo=add_control(WC_COMBOBOXW,actions[i],CBS_DROPDOWNLIST|WS_TABSTOP|WS_VSCROLL,xs[i],ys[i],ws[i],48,SC_PANEL_KEY+i,LOOK_COMBO);
        for(int vk=0x70;vk<=0x87;++vk)combo_add_key(combo,vk);for(size_t j=0;j<sizeof(special)/sizeof(special[0]);++j)combo_add_key(combo,special[j]);
        for(int vk='A';vk<='Z';++vk)combo_add_key(combo,vk);for(int vk='0';vk<='9';++vk)combo_add_key(combo,vk);
    }
    CreateWindowExW(0,L"STATIC",L"",WS_CHILD,0,0,0,0,panel,(HMENU)(INT_PTR)SC_PANEL_STATUS,instance,NULL);
    add_control(L"BUTTON",L"恢复默认",BS_PUSHBUTTON|WS_TABSTOP,434,1282,304,48,SC_PANEL_RESET,LOOK_BUTTON);
    add_control(L"BUTTON",L"保存配置",BS_DEFPUSHBUTTON|WS_TABSTOP,802,1288,198,48,IDOK,LOOK_BUTTON);
    add_control(L"BUTTON",L"关闭面板",BS_PUSHBUTTON|WS_TABSTOP,1016,1288,200,48,IDCANCEL,LOOK_BUTTON);
}
static void draw_popup_item(DRAWITEMSTRUCT *d){
    if(d->itemID==(UINT)-1)return;HBRUSH brush=CreateSolidBrush(d->itemState&ODS_SELECTED?RGB(219,232,251):RGB(243,246,251));FillRect(d->hDC,&d->rcItem,brush);DeleteObject(brush);
    wchar_t value[300];SendMessageW(d->hwndItem,CB_GETLBTEXT,d->itemID,(LPARAM)value);RECT r=d->rcItem;r.left+=pixels(13);
    SelectObject(d->hDC,ui_font);SetBkMode(d->hDC,TRANSPARENT);SetTextColor(d->hDC,RGB(62,73,91));DrawTextW(d->hDC,value,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
}
static LRESULT CALLBACK panel_proc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    if(msg==WM_CLOSE){close_panel();return 0;}
    if(msg==WM_ACTIVATE){SetWindowPos(w,LOWORD(wp)==WA_INACTIVE?HWND_NOTOPMOST:HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);return 0;}
    if(msg==WM_ERASEBKGND)return 1;
    if(msg==WM_PAINT){PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);ensure_scene();if(scene_dc)BitBlt(dc,0,0,scene_width,scene_height,scene_dc,0,0,SRCCOPY);EndPaint(w,&ps);return 0;}
    if(msg==WM_LBUTTONDOWN){POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};if(p.y<pixels(118)||(p.y>pixels(135)&&p.y<pixels(228))){ReleaseCapture();SendMessageW(w,WM_NCLBUTTONDOWN,HTCAPTION,0);return 0;}}
    if(msg==WM_MEASUREITEM){MEASUREITEMSTRUCT *m=(MEASUREITEMSTRUCT*)lp;m->itemHeight=(UINT)pixels(42);return TRUE;}
    if(msg==WM_DRAWITEM){DRAWITEMSTRUCT *d=(DRAWITEMSTRUCT*)lp;if(d->CtlType==ODT_COMBOBOX){draw_popup_item(d);return TRUE;}return TRUE;}
    if(msg==WM_HSCROLL&&!synchronizing){int id=GetDlgCtrlID((HWND)lp)-SC_PANEL_SLIDER;if(id>=0&&(size_t)id<SLIDER_COUNT){CrosshairSettings s;callbacks.read(&s);*(float*)((char*)&s+sliders[id].offset)=(float)SendMessageW((HWND)lp,TBM_GETPOS,0,0)/sliders[id].factor;changed(&s);}return 0;}
    if(msg==WM_COMMAND&&!synchronizing){int id=LOWORD(wp),notice=HIWORD(wp);CrosshairSettings s;callbacks.read(&s);
        if(id==IDCANCEL||id==543){close_panel();return 0;}
        if(id==IDOK){if(callbacks.save&&callbacks.save(&s)){status(L"配置已保存。\n下次启动时自动恢复。\nF9 随时打开和关闭面板。");emit(SC_EVENT_SAVED);}else status(L"保存失败。当前效果仍保留。\n请检查配置目录的写入权限。");return 0;}
        if(id==SC_PANEL_RESET){crosshair_defaults(&s);changed(&s);return 0;}
        if(id==SC_PANEL_CENTER){s.offset_x=s.offset_y=0;changed(&s);return 0;}
        if(id>=SC_PANEL_NAV&&id<SC_PANEL_NAV+6){active_nav=id-SC_PANEL_NAV;int targets[]={SC_PANEL_STYLE,SC_PANEL_SLIDER,IDOK,SC_PANEL_SLIDER+12,SC_PANEL_KEY+1,SC_PANEL_PREVIEW};SetFocus(GetDlgItem(panel,targets[active_nav]));
            const wchar_t *tips[]={L"六种几何准星和透明图片。\n所有修改即时预览。",L"调整大小、间隙和线条。\n颜色、透明度均可单独设置。",L"Stracker’s Loader 原生插件。\n提示仅在本机聊天框显示。\n修改后点击保存配置。",L"水平和垂直偏移以客户区\n中心为基准，可一键居中。",L"可修改五个快捷键。\n同一按键不能分配给多个动作。",L"右侧为实际像素预览。\n图片保留原始宽高比。"};status(tips[active_nav]);return 0;}
        if(id>=SC_PANEL_PRESET&&id<SC_PANEL_PRESET+7){s.style=id-SC_PANEL_PRESET;changed(&s);return 0;}
        if(id==SC_PANEL_RELOAD){synchronizing=1;refresh_files(&s);synchronizing=0;if(callbacks.reload)callbacks.reload();status(L"已重新扫描图片目录。\n当前图片已重新加载。");return 0;}
        if(id==SC_PANEL_STYLE&&notice==CBN_SELCHANGE){s.style=(int)SendDlgItemMessageW(panel,id,CB_GETCURSEL,0,0);changed(&s);return 0;}
        if(id==SC_PANEL_IMAGE&&notice==CBN_SELCHANGE){int selected=(int)SendDlgItemMessageW(panel,id,CB_GETCURSEL,0,0);if(selected!=CB_ERR){wchar_t filename[32768];SendDlgItemMessageW(panel,id,CB_GETLBTEXT,selected,(LPARAM)filename);if(wcslen(filename)<CROSSHAIR_PATH_MAX){wcscpy(s.image_file,filename);s.style=CROSSHAIR_IMAGE;changed(&s);}}return 0;}
        if(id>=SC_PANEL_KEY&&id<SC_PANEL_KEY+5&&notice==CBN_SELCHANGE){int selected=(int)SendDlgItemMessageW(panel,id,CB_GETCURSEL,0,0);int vk=(int)SendDlgItemMessageW(panel,id,CB_GETITEMDATA,selected,0);int *keys[]={&s.toggle_vk,&s.menu_vk,&s.next_style_vk,&s.next_image_vk,&s.reload_vk};*keys[id-SC_PANEL_KEY]=vk;changed(&s);return 0;}
        if(notice==BN_CLICKED){int value=IsDlgButtonChecked(panel,id)==BST_CHECKED;
            switch(id){case SC_PANEL_ENABLED:case 542:s.enabled=value;emit(value?SC_EVENT_ENABLED:SC_EVENT_DISABLED);break;case SC_PANEL_DOT:s.show_dot=value;break;case SC_PANEL_BORDER:s.outline=value?fmaxf(1,last_outline):0;break;case SC_PANEL_CHAT:s.chat_enabled=value;break;case SC_PANEL_MENU_CHAT:s.menu_chat=value;break;case SC_PANEL_FOCUS:s.hide_unfocused=value;break;case SC_PANEL_PLAYER:s.hide_without_player=value;break;default:return DefWindowProcW(w,msg,wp,lp);}changed(&s);return 0;
        }
    }
    return DefWindowProcW(w,msg,wp,lp);
}
void crosshair_panel_init(HINSTANCE module,const wchar_t *folder,const CrosshairPanelApi *api){
    instance=module;callbacks=*api;wcsncpy(textures,folder,32767);textures[32767]=0;
}
int crosshair_panel_visible(void){return panel&&IsWindowVisible(panel);}
HWND crosshair_panel_window(void){return panel;}
int crosshair_panel_toggle(HWND owner){
    if(crosshair_panel_visible()){close_panel();return 1;}owner_window=owner;
    if(!panel){
        INITCOMMONCONTROLSEX icc={sizeof(icc),ICC_BAR_CLASSES|ICC_STANDARD_CLASSES};InitCommonControlsEx(&icc);
        GdiplusStartupInput startup={0};startup.GdiplusVersion=1;if(GdiplusStartup(&graphics_token,&startup,NULL)!=Ok)return 0;
        if(GdipCreateFontFamilyFromName(L"Microsoft YaHei UI",NULL,&font_family)!=Ok)GdipCreateFontFamilyFromName(L"Segoe UI",NULL,&font_family);
        HMONITOR monitor=MonitorFromWindow(owner,MONITOR_DEFAULTTOPRIMARY);MONITORINFO info={sizeof(info)};GetMonitorInfoW(monitor,&info);
        float sx=(float)(info.rcWork.right-info.rcWork.left-36)/DESIGN_W,sy=(float)(info.rcWork.bottom-info.rcWork.top-36)/DESIGN_H;
        dpi_scale=fminf(1.15f,fminf(sx,sy));
        ui_font=CreateFontW(-pixels(22),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
        WNDCLASSW wc={0};wc.hInstance=instance;wc.lpfnWndProc=panel_proc;wc.hCursor=LoadCursorW(NULL,MAKEINTRESOURCEW(32512));wc.lpszClassName=L"MHWScreenCrosshairSettings";RegisterClassW(&wc);
        int width=pixels(DESIGN_W),height=pixels(DESIGN_H),x=info.rcWork.left+(info.rcWork.right-info.rcWork.left-width)/2,y=info.rcWork.top+(info.rcWork.bottom-info.rcWork.top-height)/2;
        panel=CreateWindowExW(WS_EX_CONTROLPARENT|WS_EX_TOOLWINDOW,wc.lpszClassName,L"怪物猎人 世界 · 准星设置",WS_POPUP|WS_SYSMENU|WS_CLIPCHILDREN,x,y,width,height,owner,NULL,instance,NULL);
        if(!panel)return 0;
        MARGINS margins={-1,-1,-1,-1};DwmExtendFrameIntoClientArea(panel,&margins);
        int backdrop=3;glass_enabled=SUCCEEDED(DwmSetWindowAttribute(panel,38,&backdrop,sizeof(backdrop)));
        int corners=2;DwmSetWindowAttribute(panel,33,&corners,sizeof(corners));
        HRGN region=CreateRoundRectRgn(pixels(15),pixels(7),pixels(1269),pixels(118),pixels(74),pixels(74));
        HRGN body=CreateRoundRectRgn(pixels(15),pixels(135),pixels(1269),pixels(1384),pixels(96),pixels(96));CombineRgn(region,region,body,RGN_OR);DeleteObject(body);SetWindowRgn(panel,region,FALSE);
        create_controls();
    }
    CrosshairSettings s;callbacks.read(&s);synchronizing=1;refresh_files(&s);synchronizing=0;sync_controls(&s);
    status(L"修改即时预览。\n点击保存配置后，\n下次启动时自动恢复。");
    ShowWindow(panel,SW_SHOWNORMAL);SetForegroundWindow(panel);SetFocus(GetDlgItem(panel,SC_PANEL_STYLE));emit(SC_EVENT_MENU_OPEN);return 1;
}
void crosshair_panel_sync(void){if(crosshair_panel_visible()){CrosshairSettings current;callbacks.read(&current);if(memcmp(&current,&shown,sizeof(current)))sync_controls(&current);}}
int crosshair_panel_message(MSG *msg){
    if(crosshair_panel_visible()&&(msg->hwnd==panel||IsChild(panel,msg->hwnd))){
        if(msg->message==WM_KEYDOWN&&msg->wParam==VK_ESCAPE){close_panel();return 1;}
        return IsDialogMessageW(panel,msg);
    }return 0;
}

#ifdef SC_PANEL_EXPORT
/* Exports the same vector scene used by WM_PAINT. This is a design render,
   with a neutral demonstration backdrop, and does not capture the desktop. */
int crosshair_panel_export_preview(const wchar_t *path){
    if(!panel)return 0;GpBitmap *output=NULL;GpGraphics *g=NULL;
    if(GdipCreateBitmapFromScan0(DESIGN_W,DESIGN_H,0,PixelFormat32bppPARGB,NULL,&output)!=Ok)return 0;
    if(GdipGetImageGraphicsContext((GpImage*)output,&g)!=Ok){GdipDisposeImage((GpImage*)output);return 0;}
    GpRectF bounds={0,0,DESIGN_W,DESIGN_H};GpLineGradient *background=NULL;
    GdipCreateLineBrushFromRect(&bounds,0xff819fb9,0xff456d8f,LinearGradientModeForwardDiagonal,WrapModeTile,&background);
    GdipFillRectangle(g,(GpBrush*)background,0,0,DESIGN_W,DESIGN_H);GdipDeleteBrush((GpBrush*)background);
    /* Muted geometry only to make translucency visible. */
    stroke(g,750,160,800,1380,0x1995abc1,95);stroke(g,1130,0,550,1200,0x16d8e2ef,150);
    int previous_nav=active_nav;active_nav=0;
    float previous_scale=dpi_scale;int previous_glass=glass_enabled;
    dpi_scale=1;glass_enabled=1;draw_scene(g);dpi_scale=previous_scale;glass_enabled=previous_glass;active_nav=previous_nav;
    if(shown.style==CROSSHAIR_CROSS){float x=1126,y=960,r=shown.size,gap=shown.gap;ARGB c=0xff33ffcc;stroke(g,x-r,y,x-gap,y,c,2);stroke(g,x+gap,y,x+r,y,c,2);stroke(g,x,y-r,x,y-gap,c,2);stroke(g,x,y+gap,x,y+r,c,2);if(shown.show_dot)ellipse(g,x-2,y-2,4,4,c);}
    GdipDeleteGraphics(g);CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    GpStatus result=GdipSaveImageToFile((GpImage*)output,path,&png,NULL);GdipDisposeImage((GpImage*)output);return result==Ok;
}
#endif
