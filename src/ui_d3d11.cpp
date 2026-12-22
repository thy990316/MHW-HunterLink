#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wincodec.h>
#include <objbase.h>
#include <wchar.h>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <algorithm>
#include "imgui.h"
#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND,UINT,WPARAM,LPARAM);
#include "ui_d3d11.h"
#include "MinHook.h"
#include "../third_party/apple-visionpro-interaction/SpatialChrome.h"
using PresentFn=HRESULT (STDMETHODCALLTYPE *)(IDXGISwapChain*,UINT,UINT);
static PresentFn original_present=nullptr;
static HMODULE plugin_module;
static HWND game_window;
static WNDPROC original_wndproc=nullptr;
static volatile LONG menu_visible=0,menu_key=0,menu_key_down=0,toggle_requested=0,reload_requested=0;
static RECT saved_mouse_clip{};static volatile LONG saved_mouse_clip_valid=0;static bool saved_mouse_clip_unrestricted=true;
static volatile LONG cursor_warp_logged=0,ui_mouse_move_logged=0,ui_mouse_click_logged=0,ui_cursor_sample_logged=0;
using SetCursorPosFn=BOOL (WINAPI *)(int,int);static SetCursorPosFn original_set_cursor_pos=nullptr;
static SRWLOCK input_lock=SRWLOCK_INIT;
typedef struct {UINT msg;WPARAM wparam;LPARAM lparam;} QueuedInput;
static QueuedInput input_queue[256];static size_t input_head,input_count;
static HunterLinkUiApi api{};
static ID3D11Device *device;static ID3D11DeviceContext *context;static IDXGISwapChain *active_swapchain;
static std::wstring plugin_directory,image_path,status_text=L"配置修改即时预览。按 F9 打开平台设置。";
static ID3D11ShaderResourceView *image_srv;static UINT image_w,image_h;
static bool imgui_ready=false;static CrosshairSettings last_rendered{};static int selected_module=0;
static ImFont *font_caption=nullptr,*font_body=nullptr,*font_card_title=nullptr,*font_page_title=nullptr;
static LRESULT CALLBACK game_wndproc(HWND,UINT,WPARAM,LPARAM);
static void log_message(const char *text){if(api.log)api.log(text);}
static BOOL WINAPI guarded_set_cursor_pos(int x,int y){
    if(hunterlink_ui_visible()){
        if(InterlockedCompareExchange(&cursor_warp_logged,1,0)==0)log_message("UI suppressed the game's SetCursorPos warp while the settings panel was open.");
        return TRUE;
    }
    return original_set_cursor_pos?original_set_cursor_pos(x,y):FALSE;
}
static bool hook_cursor_position_api(){
    LPVOID target=nullptr;MH_STATUS created=MH_CreateHookApiEx(L"user32.dll","SetCursorPos",(LPVOID)guarded_set_cursor_pos,(LPVOID*)&original_set_cursor_pos,&target);
    if(created!=MH_OK){log_message("UI cursor warp hook unavailable. The panel will use normal Win32 mouse input.");return false;}
    MH_STATUS enabled=MH_EnableHook(target);if(enabled!=MH_OK){MH_RemoveHook(target);original_set_cursor_pos=nullptr;log_message("UI cursor warp hook could not be enabled. The panel will use normal Win32 mouse input.");return false;}
    log_message("UI cursor warp guard active while the settings panel is open.");return true;
}
static bool mouse_clip_is_unrestricted(const RECT &clip){
    LONG left=GetSystemMetrics(SM_XVIRTUALSCREEN),top=GetSystemMetrics(SM_YVIRTUALSCREEN);
    LONG right=left+GetSystemMetrics(SM_CXVIRTUALSCREEN),bottom=top+GetSystemMetrics(SM_CYVIRTUALSCREEN);
    return clip.left==left&&clip.top==top&&clip.right==right&&clip.bottom==bottom;
}
static void begin_ui_mouse_capture(){
    RECT clip{};if(GetClipCursor(&clip)){saved_mouse_clip=clip;saved_mouse_clip_unrestricted=mouse_clip_is_unrestricted(clip);InterlockedExchange(&saved_mouse_clip_valid,1);}
    ClipCursor(nullptr);
}
static void keep_ui_mouse_unclipped(){
    if(GetForegroundWindow()!=game_window)return;
    RECT clip{};if(GetClipCursor(&clip)&&!mouse_clip_is_unrestricted(clip))ClipCursor(nullptr);
}
static void end_ui_mouse_capture(){
    if(InterlockedExchange(&saved_mouse_clip_valid,0)){if(saved_mouse_clip_unrestricted)ClipCursor(nullptr);else ClipCursor(&saved_mouse_clip);}
}
static void set_menu_visible(bool visible){
    LONG was_visible=InterlockedExchange(&menu_visible,visible?1:0);
    if(visible&&!was_visible){InterlockedExchange(&cursor_warp_logged,0);InterlockedExchange(&ui_mouse_move_logged,0);InterlockedExchange(&ui_mouse_click_logged,0);InterlockedExchange(&ui_cursor_sample_logged,0);begin_ui_mouse_capture();}
    else if(!visible&&was_visible){end_ui_mouse_capture();AcquireSRWLockExclusive(&input_lock);input_head=input_count=0;ReleaseSRWLockExclusive(&input_lock);}
}
static void release_image(){if(image_srv){image_srv->Release();image_srv=nullptr;}image_path.clear();image_w=image_h=0;}
static std::wstring texture_path(const CrosshairSettings &s){return plugin_directory+L"\\textures\\"+s.image_file;}
static void load_png(ID3D11Device *d,const CrosshairSettings &s,bool force=false){
    std::wstring path=texture_path(s);if(!force&&image_srv&&path==image_path)return;release_image();
    IWICImagingFactory *factory=nullptr;IWICBitmapDecoder *decoder=nullptr;IWICBitmapFrameDecode *frame=nullptr;IWICFormatConverter *converter=nullptr;
    HRESULT hr=CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory));
    if(SUCCEEDED(hr))hr=factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnLoad,&decoder);
    if(SUCCEEDED(hr))hr=decoder->GetFrame(0,&frame);if(SUCCEEDED(hr))hr=factory->CreateFormatConverter(&converter);
    if(SUCCEEDED(hr))hr=converter->Initialize(frame,GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom);
    if(SUCCEEDED(hr))hr=converter->GetSize(&image_w,&image_h);
    if(SUCCEEDED(hr)&&(image_w>4096||image_h>4096||(uint64_t)image_w*image_h>16777216))hr=E_INVALIDARG;
    std::vector<BYTE> pixels;if(SUCCEEDED(hr)){pixels.resize((size_t)image_w*image_h*4);hr=converter->CopyPixels(nullptr,image_w*4,(UINT)pixels.size(),pixels.data());}
    if(SUCCEEDED(hr)){D3D11_TEXTURE2D_DESC desc{};desc.Width=image_w;desc.Height=image_h;desc.MipLevels=1;desc.ArraySize=1;desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.SampleDesc.Count=1;desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;D3D11_SUBRESOURCE_DATA data{pixels.data(),image_w*4,0};ID3D11Texture2D *tex=nullptr;hr=d->CreateTexture2D(&desc,&data,&tex);if(SUCCEEDED(hr)){hr=d->CreateShaderResourceView(tex,nullptr,&image_srv);tex->Release();}if(SUCCEEDED(hr))image_path=path;}
    if(converter)converter->Release();if(frame)frame->Release();if(decoder)decoder->Release();if(factory)factory->Release();if(FAILED(hr)){release_image();status_text=L"PNG 无法读取。请确认图片位于插件 textures 文件夹。";}
}
static ImVec4 ui_accent(int theme){return spatial_theme::Get(theme).accent;}
static ImU32 ui_color(ImVec4 color,int alpha){return spatial_chrome::Color(color,alpha/255.0f);}
static spatial_theme::Palette glass_material(int theme,float opacity){
    spatial_theme::Palette p=spatial_theme::Get(theme);float a=std::clamp(opacity,.45f,1.0f);
    if(!p.light){
        ImVec4 mist=spatial_chrome::Mix(p.accent,ImVec4(.80f,.84f,.88f,1.0f),.72f);
        p.shell=spatial_chrome::Mix(p.shell,mist,.80f);p.sidebar=spatial_chrome::Mix(p.sidebar,mist,.76f);
        p.surface=spatial_chrome::Mix(p.surface,mist,.78f);p.field=spatial_chrome::Mix(p.field,mist,.70f);
        p.hover=spatial_chrome::Mix(p.hover,mist,.52f);p.active=spatial_chrome::Mix(p.active,mist,.46f);
    }
    p.shell=spatial_chrome::Opacity(p.shell,(p.light?.72f:.68f)*a);
    p.sidebar=spatial_chrome::Opacity(p.sidebar,(p.light?.62f:.58f)*a);
    p.surface=spatial_chrome::Opacity(p.surface,(p.light?.70f:.66f)*a);
    p.field=spatial_chrome::Opacity(p.field,(p.light?.78f:.74f)*a);
    p.hover=spatial_chrome::Opacity(p.hover,(p.light?.84f:.80f)*a);
    p.active=spatial_chrome::Opacity(p.active,(p.light?.92f:.88f)*a);
    p.border=spatial_chrome::Opacity(p.border,p.light?.38f:.32f);
    return p;
}
static void apply_theme(const CrosshairSettings &s){
    ImGuiStyle &st=ImGui::GetStyle();st=ImGuiStyle();st.ScaleAllSizes(std::clamp(s.platform.scale,.75f,1.5f));
    st.WindowRounding=25;st.ChildRounding=19;st.FrameRounding=14;st.PopupRounding=14;st.GrabRounding=10;st.ScrollbarRounding=11;
    st.WindowPadding=ImVec2(20,16);st.FramePadding=ImVec2(12,8);st.ItemSpacing=ImVec2(11,9);st.ItemInnerSpacing=ImVec2(9,7);
    st.WindowBorderSize=0;st.ChildBorderSize=0;st.FrameBorderSize=0;st.ScrollbarSize=9;
    spatial_theme::Palette p=glass_material(s.platform.theme,s.platform.opacity);ImVec4 *c=st.Colors;
    c[ImGuiCol_Text]=p.ink;c[ImGuiCol_TextDisabled]=p.muted;
    c[ImGuiCol_WindowBg]=spatial_chrome::Opacity(p.shell,p.light?.42f:.38f);c[ImGuiCol_ChildBg]=spatial_chrome::Opacity(p.surface,.20f);
    c[ImGuiCol_PopupBg]=spatial_chrome::Opacity(p.surface,std::min(.42f,p.surface.w+.18f));
    c[ImGuiCol_TitleBg]=spatial_chrome::Opacity(p.shell,.76f);c[ImGuiCol_TitleBgActive]=spatial_chrome::Opacity(p.shell,.96f);c[ImGuiCol_TitleBgCollapsed]=spatial_chrome::Opacity(p.shell,.62f);
    c[ImGuiCol_Border]=p.border;c[ImGuiCol_BorderShadow]=ImVec4(.02f,.04f,.08f,.10f);
    c[ImGuiCol_FrameBg]=p.field;c[ImGuiCol_FrameBgHovered]=p.hover;c[ImGuiCol_FrameBgActive]=p.active;
    c[ImGuiCol_Button]=p.surface;c[ImGuiCol_ButtonHovered]=p.hover;c[ImGuiCol_ButtonActive]=p.active;
    c[ImGuiCol_CheckMark]=p.accent;c[ImGuiCol_SliderGrab]=p.accent;c[ImGuiCol_SliderGrabActive]=p.active;
    c[ImGuiCol_Header]=p.surface;c[ImGuiCol_HeaderHovered]=p.hover;c[ImGuiCol_HeaderActive]=p.active;
    c[ImGuiCol_Separator]=p.border;c[ImGuiCol_SeparatorHovered]=p.accent;c[ImGuiCol_SeparatorActive]=p.accent;
    c[ImGuiCol_ScrollbarBg]=spatial_chrome::Opacity(p.field,.22f);c[ImGuiCol_ScrollbarGrab]=spatial_chrome::Opacity(p.accent,.30f);c[ImGuiCol_ScrollbarGrabHovered]=spatial_chrome::Opacity(p.accent,.55f);c[ImGuiCol_ScrollbarGrabActive]=p.accent;
}
static void brand_mark(ImDrawList *d,ImVec2 p,float z,int theme,float opacity){spatial_chrome::Emblem(d,p,z,glass_material(theme,opacity),1.0f,ImGui::GetTime(),false,false);}
static void draw_nav_icon(ImDrawList *d,int page,ImVec2 c,ImU32 col){
    if(page==0){d->AddCircle(c,8,col,24,1.4f);d->AddText(ImVec2(c.x-2.3f,c.y-6.2f),col,"i");}
    else if(page==1){d->AddCircle(c,6.5f,col,24,1.4f);d->AddLine(ImVec2(c.x-10,c.y),ImVec2(c.x-4,c.y),col,1.4f);d->AddLine(ImVec2(c.x+4,c.y),ImVec2(c.x+10,c.y),col,1.4f);d->AddLine(ImVec2(c.x,c.y-10),ImVec2(c.x,c.y-4),col,1.4f);d->AddLine(ImVec2(c.x,c.y+4),ImVec2(c.x,c.y+10),col,1.4f);}
    else if(page==2){d->AddCircle(c,7,col,24,1.4f);d->AddLine(ImVec2(c.x-4,c.y+4),ImVec2(c.x+5,c.y-5),col,1.6f);d->AddTriangleFilled(ImVec2(c.x+4,c.y-8),ImVec2(c.x+8,c.y-4),ImVec2(c.x+7,c.y-9),col);}
    else if(page==3){d->AddCircle(ImVec2(c.x-3,c.y),4.4f,col,20,1.5f);d->AddLine(ImVec2(c.x+1,c.y),ImVec2(c.x+9,c.y),col,1.6f);d->AddLine(ImVec2(c.x+6,c.y),ImVec2(c.x+6,c.y+4),col,1.4f);d->AddLine(ImVec2(c.x+9,c.y),ImVec2(c.x+9,c.y+3),col,1.4f);}
    else if(page==4){for(int i=-1;i<=1;++i){float y=c.y+i*5;d->AddLine(ImVec2(c.x-8,y),ImVec2(c.x+8,y),col,1.2f);float x=c.x+(i==0?3.0f:(i<0?-3.0f:0.0f));d->AddCircleFilled(ImVec2(x,y),2.0f,col);}}
    else {d->AddCircle(c,8,col,24,1.4f);d->AddText(ImVec2(c.x-2.3f,c.y-6.2f),col,"i");}
}
static void draw_backdrop(ImGuiViewport *vp,const CrosshairSettings &s,ImVec2 panel_pos,ImVec2 panel_size){
    ImDrawList *d=ImGui::GetBackgroundDrawList();const auto &palette=spatial_theme::Get(s.platform.theme);ImVec2 wash_end(vp->Pos.x+vp->Size.x,vp->Pos.y+vp->Size.y);d->AddRectFilledMultiColor(vp->Pos,wash_end,IM_COL32(218,232,242,18),IM_COL32(195,221,236,16),IM_COL32(180,215,232,14),IM_COL32(210,227,239,18));ImVec2 glow(vp->Pos.x+vp->Size.x*.78f,vp->Pos.y+vp->Size.y*.22f);
    for(int i=8;i>=1;--i){ImVec4 tint=spatial_chrome::Opacity(palette.accent,.004f+i*.002f);d->AddCircleFilled(glow,45.0f+i*27.0f,spatial_chrome::Color(tint),64);}
    for(int i=0;i<38;++i){float x=vp->Pos.x+std::fmod((float)(i*173+97),(float)vp->Size.x);float y=vp->Pos.y+std::fmod((float)(i*97+43),(float)vp->Size.y);float r=(i%7==0)?1.5f:.8f;ImVec4 dust=spatial_chrome::Opacity(palette.accent,(i%4==0)?.15f:.075f);d->AddCircleFilled(ImVec2(x,y),r,spatial_chrome::Color(dust));}
    spatial_chrome::Shell(d,panel_pos,panel_size,26.0f,palette,s.platform.scale,s.platform.opacity,ImGui::GetTime(),false);
}
static bool checkbox_int(const char *name,int *value){bool b=*value!=0;if(ImGui::Checkbox(name,&b)){*value=b?1:0;return true;}return false;}
static bool key_combo(const char *label,int *vk,float width=160.0f){static const char *n[]={"F1","F2","F3","F4","F5","F6","F7","F8","F9","F10","F11","F12","Insert","Delete","Home","End","PageUp","PageDown","A","B","C","D","E","F","G","H","I","J","K","L","M","N","O","P","Q","R","S","T","U","V","W","X","Y","Z"};static const int v[]={0x70,0x71,0x72,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x7b,0x2d,0x2e,0x24,0x23,0x21,0x22,'A','B','C','D','E','F','G','H','I','J','K','L','M','N','O','P','Q','R','S','T','U','V','W','X','Y','Z'};int active=0;for(size_t i=0;i<IM_ARRAYSIZE(v);++i)if(v[i]==*vk)active=(int)i;ImGui::SetNextItemWidth(width);bool changed=false;if(ImGui::BeginCombo(label,n[active])){for(int i=0;i<IM_ARRAYSIZE(v);++i)if(ImGui::Selectable(n[i],i==active)){*vk=v[i];changed=true;}ImGui::EndCombo();}return changed;}
static void draw_crosshair_preview(const CrosshairSettings &s){ImVec2 p=ImGui::GetCursorScreenPos();float w=ImGui::GetContentRegionAvail().x,h=140;ImDrawList *d=ImGui::GetWindowDrawList();d->AddRectFilled(p,ImVec2(p.x+w,p.y+h),IM_COL32(12,19,29,255),11);ImVec2 c(p.x+w*.5f,p.y+h*.5f);float r=s.size,g=s.gap,t=s.thickness;ImU32 fg=ImGui::ColorConvertFloat4ToU32(ImVec4(s.color[0],s.color[1],s.color[2],s.opacity)),edge=IM_COL32(0,0,0,(int)(215*s.opacity));if(s.style==CROSSHAIR_RING){d->AddCircle(c,r,edge,48,t+s.outline*2);d->AddCircle(c,r,fg,48,t);}else if(s.style==CROSSHAIR_DOT)d->AddCircleFilled(c,fmaxf(2,r*.28f),fg);else if(s.style==CROSSHAIR_DIAMOND){ImVec2 a(c.x,c.y-r),b(c.x+r,c.y),q(c.x,c.y+r),e(c.x-r,c.y);d->AddLine(a,b,fg,t);d->AddLine(b,q,fg,t);d->AddLine(q,e,fg,t);d->AddLine(e,a,fg,t);}else{d->AddLine(ImVec2(c.x-r,c.y),ImVec2(c.x-g,c.y),edge,t+s.outline*2);d->AddLine(ImVec2(c.x+g,c.y),ImVec2(c.x+r,c.y),edge,t+s.outline*2);d->AddLine(ImVec2(c.x,c.y-r),ImVec2(c.x,c.y-g),edge,t+s.outline*2);d->AddLine(ImVec2(c.x,c.y+g),ImVec2(c.x,c.y+r),edge,t+s.outline*2);d->AddLine(ImVec2(c.x-r,c.y),ImVec2(c.x-g,c.y),fg,t);d->AddLine(ImVec2(c.x+g,c.y),ImVec2(c.x+r,c.y),fg,t);d->AddLine(ImVec2(c.x,c.y-r),ImVec2(c.x,c.y-g),fg,t);d->AddLine(ImVec2(c.x,c.y+g),ImVec2(c.x,c.y+r),fg,t);if(s.show_dot)d->AddCircleFilled(c,2,fg);}ImGui::Dummy(ImVec2(w,h));}
static void draw_crosshair(const CrosshairSettings &s){if(!s.enabled||hunterlink_ui_visible())return;ImDrawList *d=ImGui::GetBackgroundDrawList();ImVec2 c(ImGui::GetIO().DisplaySize.x*.5f+s.offset_x,ImGui::GetIO().DisplaySize.y*.5f+s.offset_y);float r=s.size,g=s.gap,t=s.thickness;ImU32 fg=ImGui::ColorConvertFloat4ToU32(ImVec4(s.color[0],s.color[1],s.color[2],s.opacity)),edge=IM_COL32(0,0,0,(int)(220*s.opacity));if(s.style==CROSSHAIR_IMAGE){if(!image_srv||image_path!=texture_path(s))load_png(device,s);if(image_srv){float w=s.image_width,h=w*(float)image_h/(float)image_w,x=w*s.image_anchor_x,y=h*s.image_anchor_y;d->AddImage((ImTextureID)image_srv,ImVec2(c.x-x,c.y-y),ImVec2(c.x+w-x,c.y+h-y),ImVec2(0,0),ImVec2(1,1),IM_COL32(255,255,255,(int)(s.opacity*255)));return;}}if(s.style==CROSSHAIR_DOT){d->AddCircleFilled(c,fmaxf(2,r*.28f),fg);return;}if(s.style==CROSSHAIR_RING){d->AddCircle(c,r,edge,48,t+s.outline*2);d->AddCircle(c,r,fg,48,t);return;}if(s.style==CROSSHAIR_DIAMOND){ImVec2 a(c.x,c.y-r),b(c.x+r,c.y),q(c.x,c.y+r),e(c.x-r,c.y);d->AddLine(a,b,fg,t);d->AddLine(b,q,fg,t);d->AddLine(q,e,fg,t);d->AddLine(e,a,fg,t);return;}d->AddLine(ImVec2(c.x-r,c.y),ImVec2(c.x-g,c.y),edge,t+s.outline*2);d->AddLine(ImVec2(c.x+g,c.y),ImVec2(c.x+r,c.y),edge,t+s.outline*2);d->AddLine(ImVec2(c.x,c.y-r),ImVec2(c.x,c.y-g),edge,t+s.outline*2);d->AddLine(ImVec2(c.x,c.y+g),ImVec2(c.x,c.y+r),edge,t+s.outline*2);d->AddLine(ImVec2(c.x-r,c.y),ImVec2(c.x-g,c.y),fg,t);d->AddLine(ImVec2(c.x+g,c.y),ImVec2(c.x+r,c.y),fg,t);d->AddLine(ImVec2(c.x,c.y-r),ImVec2(c.x,c.y-g),fg,t);d->AddLine(ImVec2(c.x,c.y+g),ImVec2(c.x,c.y+r),fg,t);if(s.show_dot)d->AddCircleFilled(c,2,fg);}

static void draw_section_intro(const char *eyebrow,const char *title,const char *subtitle){
    ImGui::PushFont(font_caption);ImGui::TextDisabled("%s",eyebrow);ImGui::PopFont();ImGui::Spacing();
    ImGui::PushFont(font_page_title);ImGui::Text("%s",title);ImGui::PopFont();
    ImGui::PushFont(font_caption);ImGui::TextDisabled("%s",subtitle);ImGui::PopFont();ImGui::Spacing();
}
struct MaterialCardScope {ImDrawList *draw;ImVec2 position;float width,min_height;int theme;float opacity,scale,emphasis;};
static MaterialCardScope active_material_card{};
static void begin_material_card(const char *id,float min_height,const CrosshairSettings &s,float emphasis=0.16f){
    ImVec2 p=ImGui::GetCursorScreenPos();float w=ImGui::GetContentRegionAvail().x;
    active_material_card={ImGui::GetWindowDrawList(),p,w,min_height,s.platform.theme,s.platform.opacity,s.platform.scale,emphasis};
    ImGui::PushID(id);active_material_card.draw->ChannelsSplit(2);active_material_card.draw->ChannelsSetCurrent(1);
    ImGui::SetCursorScreenPos(ImVec2(p.x+18.0f,p.y+14.0f));ImGui::BeginGroup();
}
static void end_material_card(){
    ImGui::EndGroup();ImVec2 content_max=ImGui::GetItemRectMax();float measured=content_max.y-active_material_card.position.y+16.0f;
    float height=std::max(active_material_card.min_height,measured);active_material_card.draw->ChannelsSetCurrent(0);
    spatial_chrome::Panel(active_material_card.draw,active_material_card.position,ImVec2(active_material_card.width,height),16.0f,
        glass_material(active_material_card.theme,active_material_card.opacity),active_material_card.scale,1.0f,active_material_card.emphasis);
    active_material_card.draw->ChannelsMerge();ImGui::PopID();ImGui::SetCursorScreenPos(active_material_card.position);
    ImGui::Dummy(ImVec2(active_material_card.width,height));ImGui::Spacing();
}
static void draw_card_title(const char *title){ImGui::PushFont(font_card_title);ImGui::Text("%s",title);ImGui::PopFont();}
static void draw_list_text(ImDrawList *draw,ImFont *font,float size,ImVec2 position,ImU32 color,const char *text){if(!font){draw->AddText(position,color,text);return;}draw->AddText(font,size*ImGui::GetIO().FontGlobalScale,position,color,text);}
static void draw_module_gear(ImDrawList *draw,ImVec2 center,ImU32 color){
    draw->AddCircle(center,5.2f,color,24,1.45f);
    draw->AddCircleFilled(center,1.65f,color,12);
    for(int i=0;i<8;++i){float a=(float)i*0.785398163f;ImVec2 p0(center.x+std::cos(a)*6.4f,center.y+std::sin(a)*6.4f);ImVec2 p1(center.x+std::cos(a)*8.1f,center.y+std::sin(a)*8.1f);draw->AddLine(p0,p1,color,1.45f);}
}
static void draw_module_row(const char *id,const char *title,const char *subtitle,int *enabled,bool available,const char *unavailable_hint,int detail,const CrosshairSettings &s){
    ImVec2 pos=ImGui::GetCursorScreenPos();float width=ImGui::GetContentRegionAvail().x;const float height=64.0f;
    spatial_chrome::Panel(ImGui::GetWindowDrawList(),pos,ImVec2(width,height),14.0f,glass_material(s.platform.theme,s.platform.opacity),s.platform.scale,1.0f,available?.20f:.08f);
    ImDrawList *draw=ImGui::GetWindowDrawList();const auto &palette=spatial_theme::Get(s.platform.theme);
    draw->PushClipRect(ImVec2(pos.x+8,pos.y+2),ImVec2(pos.x+width-119,pos.y+height-2),true);
    draw_list_text(draw,font_card_title,17.0f,ImVec2(pos.x+14,pos.y+8),ImGui::GetColorU32(ImGuiCol_Text),title);
    draw_list_text(draw,font_caption,12.5f,ImVec2(pos.x+14,pos.y+36),ui_color(palette.muted,available?215:155),subtitle);draw->PopClipRect();
    ImVec2 switch_pos(pos.x+width-106.0f,pos.y+15.0f);ImGui::SetCursorScreenPos(switch_pos);ImGui::PushID(id);ImGui::InvisibleButton("##module_switch",ImVec2(46,34));bool switch_hovered=ImGui::IsItemHovered();if(switch_hovered&&!available&&unavailable_hint)ImGui::SetTooltip("%s",unavailable_hint);if(available&&ImGui::IsItemClicked()&&enabled)*enabled=!*enabled;
    ImDrawList *controls=ImGui::GetWindowDrawList();float cy=switch_pos.y+17.0f;bool on=available&&enabled&&*enabled;ImU32 track=on?ui_color(palette.accent,235):ui_color(palette.muted,available?105:65);controls->AddRectFilled(switch_pos,ImVec2(switch_pos.x+46,switch_pos.y+34),track,17.0f);controls->AddCircleFilled(ImVec2(switch_pos.x+(on?29.0f:17.0f),cy),10.0f,ui_color(palette.shell,245),24);
    ImVec2 gear_pos(pos.x+width-51.0f,pos.y+15.0f);ImGui::SetCursorScreenPos(gear_pos);ImGui::InvisibleButton("##module_settings",ImVec2(36,34));bool gear_hovered=ImGui::IsItemHovered();if(ImGui::IsItemClicked())selected_module=detail;if(gear_hovered)ImGui::SetTooltip("打开模块参数");draw_module_gear(ImGui::GetWindowDrawList(),ImVec2(gear_pos.x+18,gear_pos.y+17),ui_color(gear_hovered?palette.accent:palette.muted,gear_hovered?245:205));
    ImGui::PopID();ImGui::SetCursorScreenPos(pos);ImGui::Dummy(ImVec2(width,height));ImGui::Spacing();
}
static void draw_module_list(CrosshairSettings &s,int category){
    if(category==1){
        draw_section_intro("DISPLAY  /  02","显示模块","每项功能独立启用，齿轮进入对应参数页。\n");
        begin_material_card("##display_modules",112,s,.18f);
        draw_module_row("crosshair","准星系统","屏幕中心准星、透明 PNG、样式和位置设置",&s.enabled,true,nullptr,1,s);
        end_material_card();
    }else if(category==2){
        draw_section_intro("COMBAT  /  03","战斗模块","镜头协同与攻击辅助。\n");
        begin_material_card("##combat_modules",112,s,.18f);
        draw_module_row("camera_facing","屏幕朝向攻击","攻击时将猎人的水平朝向对齐镜头方向",&s.facing.enabled,true,nullptr,2,s);
        end_material_card();
    }else{
        draw_section_intro("GATHERING  /  04","采集与物品","一触采集保留首次动作，自动拾取遵守原版交互范围。\n");
        begin_material_card("##gathering_modules",260,s,.18f);
        draw_module_row("one_touch_gathering","一触采集","手动交互并抓取一次后，完成同一采集点的剩余次数",&s.one_touch_enabled,true,nullptr,3,s);
        draw_module_row("auto_pickup","自动拾取","进入原版交互距离，仅拾取当前有效的物品提示",&s.auto_pickup_enabled,true,nullptr,4,s);
        draw_module_row("item_box_restock","物品箱整理与补充","多余物品存入箱子，消耗后从箱子补充",&s.pouch_enabled,true,nullptr,5,s);
        end_material_card();
    }
}
static void draw_slider_cell(const char *label,const char *id,float *value,float minimum,float maximum,const char *format,float width){
    ImGui::BeginGroup();ImGui::TextUnformatted(label);ImGui::SetNextItemWidth(width);ImGui::SliderFloat(id,value,minimum,maximum,format);ImGui::EndGroup();
}
static void draw_aim(CrosshairSettings &s){
    draw_section_intro("DISPLAY  /  02","显示","准星、颜色、透明图片和屏幕位置。\n");
    begin_material_card("##aim_preview",174,s,.32f);ImGui::PushFont(font_caption);ImGui::TextDisabled("LIVE PREVIEW");ImGui::PopFont();draw_crosshair_preview(s);end_material_card();
    begin_material_card("##aim_shape",230,s,.18f);
    draw_card_title("准星样式");ImGui::SameLine();ImGui::SetNextItemWidth(-1);const char *items[]={"极简圆点","空心十字","圆环准星","四角框","菱形","猎人刻度","透明 PNG 图片"};ImGui::Combo("##aim_style",&s.style,items,7);
    ImGui::Spacing();checkbox_int("启用准星##aim_enabled",&s.enabled);ImGui::SameLine();checkbox_int("中心标点##aim_dot",&s.show_dot);ImGui::Spacing();float aim_available=ImGui::GetContentRegionAvail().x;float aim_half=(aim_available-14.0f)*.5f;draw_slider_cell("大小","##aim_size",&s.size,2,150,"%.0f px",aim_half);ImGui::SameLine(0,14.0f);draw_slider_cell("中心间隙","##aim_gap",&s.gap,0,100,"%.0f px",aim_half);ImGui::Spacing();draw_slider_cell("线条宽度","##aim_thickness",&s.thickness,.5f,16,"%.1f px",aim_half);ImGui::SameLine(0,14.0f);draw_slider_cell("描边宽度","##aim_outline",&s.outline,0,8,"%.1f px",aim_half);
    ImGui::Separator();ImGui::TextDisabled("准星快捷键");key_combo("显示开关##aim_toggle_key",&s.toggle_vk,116);ImGui::SameLine();key_combo("切换预设##aim_style_key",&s.next_style_vk,116);key_combo("透明 PNG##aim_image_key",&s.next_image_vk,116);ImGui::SameLine();key_combo("刷新图片##aim_reload_key",&s.reload_vk,116);if(!crosshair_validate_keys(&s))ImGui::TextColored(ImVec4(.80f,.18f,.14f,1),"快捷键重复，请检查各功能齿轮页中的绑定。");
    end_material_card();
    begin_material_card("##aim_color",330,s,.14f);
    draw_card_title("颜色与位置");float opacity_percent=s.opacity*100.0f;if(ImGui::SliderFloat("透明度##aim_opacity",&opacity_percent,5.0f,100.0f,"%.0f%%"))s.opacity=opacity_percent/100.0f;
    ImGui::ColorEdit3("颜色##aim_color_picker",s.color,ImGuiColorEditFlags_NoInputs);ImGui::SliderFloat("水平偏移##aim_x",&s.offset_x,-500,500,"%.0f px");ImGui::SliderFloat("垂直偏移##aim_y",&s.offset_y,-500,500,"%.0f px");
    char filename[CROSSHAIR_PATH_MAX]{};WideCharToMultiByte(CP_UTF8,0,s.image_file,-1,filename,sizeof(filename),nullptr,nullptr);if(ImGui::InputText("PNG 文件##aim_file",filename,sizeof(filename)))MultiByteToWideChar(CP_UTF8,0,filename,-1,s.image_file,CROSSHAIR_PATH_MAX);ImGui::SliderFloat("图片宽度##aim_image_width",&s.image_width,4,500,"%.0f px");ImGui::SliderFloat("图片旋转##aim_rotation",&s.image_rotation,-180,180,"%.0f°");if(ImGui::Button("重新加载 PNG##aim_reload")){InterlockedExchange(&reload_requested,1);status_text=L"已重新加载 PNG。";}
    end_material_card();
}
static void draw_combat(CrosshairSettings &s){
    draw_section_intro("COMBAT  /  03","战斗","镜头协同和屏幕朝向攻击。\n");
    begin_material_card("##combat_state",118,s,.28f);draw_card_title("模块状态");checkbox_int("屏幕朝向攻击##combat_enabled",&s.facing.enabled);ImGui::TextWrapped("按住触发键发动攻击时，将猎人水平朝向对齐镜头方向。松开后停止调整，不会持续锁定。");end_material_card();
    begin_material_card("##combat_controls",250,s,.16f);
    draw_card_title("模块控制");key_combo("功能开关##combat_key",&s.facing.toggle_vk);ImGui::TextDisabled("修饰键");ImGui::CheckboxFlags("Ctrl##combat_ctrl",(unsigned*)&s.facing.toggle_modifiers,CAMERA_MOD_CTRL);ImGui::SameLine();ImGui::CheckboxFlags("Alt##combat_alt",(unsigned*)&s.facing.toggle_modifiers,CAMERA_MOD_ALT);ImGui::SameLine();ImGui::CheckboxFlags("Shift##combat_shift",(unsigned*)&s.facing.toggle_modifiers,CAMERA_MOD_SHIFT);
    ImGui::Separator();ImGui::Text("攻击触发键");bool left=false,right=false;for(size_t i=0;i<s.facing.attack_count;++i){left|=s.facing.attack_keys[i]==1;right|=s.facing.attack_keys[i]==2;}if(ImGui::Checkbox("鼠标左键##combat_left",&left)||ImGui::Checkbox("鼠标右键##combat_right",&right)){s.facing.attack_count=0;if(left)s.facing.attack_keys[s.facing.attack_count++]=1;if(right)s.facing.attack_keys[s.facing.attack_count++]=2;}checkbox_int("显示本地聊天提示##combat_notice",&s.facing.notifications);checkbox_int("光标可见时暂停转向##combat_cursor",&s.facing.ignore_cursor);end_material_card();
}
static bool requested_window_size;
static void draw_interface(CrosshairSettings &s){
    bool size_changed=false;draw_section_intro("SETTINGS  /  05","设置","界面布局、平台唤出与本地提示偏好。\n");
    begin_material_card("##interface_scale",260,s,.20f);draw_card_title("界面与窗口");ImGui::SliderFloat("界面缩放##interface_scale_value",&s.platform.scale,.75f,1.5f,"%.2f");float opacity_percent=s.platform.opacity*100.0f;if(ImGui::SliderFloat("玻璃透明度##interface_opacity",&opacity_percent,65.0f,100.0f,"%.0f%%"))s.platform.opacity=opacity_percent/100.0f;size_changed|=ImGui::SliderFloat("窗口宽度##interface_width",&s.platform.panel_width,760,1700,"%.0f px");size_changed|=ImGui::SliderFloat("窗口高度##interface_height",&s.platform.panel_height,560,1200,"%.0f px");if(size_changed)requested_window_size=true;ImGui::TextDisabled("主题在左侧下方切换，窗口尺寸在下一帧应用。");if(ImGui::Button("恢复推荐尺寸##interface_reset")){s.platform.panel_width=960;s.platform.panel_height=660;requested_window_size=true;}end_material_card();
    begin_material_card("##platform_behavior",180,s,.14f);draw_card_title("平台控制与提示");key_combo("唤出 / 收起平台面板##interface_menu_key",&s.menu_vk,150);checkbox_int("本地聊天提示##interface_chat",&s.chat_enabled);ImGui::SameLine();checkbox_int("面板开关提示##interface_menu_chat",&s.menu_chat);ImGui::TextWrapped("提示只显示在本机游戏聊天框，不会发送联机消息。每项功能的快捷键在对应齿轮页设置。");if(!crosshair_validate_keys(&s))ImGui::TextColored(ImVec4(.80f,.18f,.14f,1),"平台或功能快捷键有重复绑定，请检查相关参数页。");end_material_card();
    begin_material_card("##interface_about",78,s,.10f);if(ImGui::Button("查看关于 HUNTERLINK##interface_about_button")){s.platform.page=0;selected_module=0;}ImGui::SameLine();ImGui::TextDisabled("配置保存在插件目录的 HunterLink.ini");end_material_card();
}
static void draw_one_touch_settings(CrosshairSettings &s){
    draw_section_intro("GATHERING  /  04","一触采集","手动按下游戏交互键，完成一次原版动作后补完同一目标剩余次数。\n");
    begin_material_card("##one_touch_state",288,s,.18f);
    draw_card_title("先手动交互，再补完同一点位");
    checkbox_int("启用一触采集##one_touch_enabled_detail",&s.one_touch_enabled);
    key_combo("模块开关键##one_touch_key",&s.one_touch_vk);
    ImGui::TextWrapped("F1 只切换功能开关。走近和出现提示都不会采集。按游戏原有交互键后，模组确认首个物品已实际获得，才继续同一点位。");
    ImGui::Separator();
    int complete = s.one_touch_gather_all || s.one_touch_mine_all;
    if(checkbox_int("采集点、矿脉与骨冢一把完成##one_touch_complete",&complete)){
        s.one_touch_gather_all=complete;s.one_touch_mine_all=complete;
    }
    ImGui::TextWrapped("覆盖植物、矿脉和骨冢等已验证的有限多次数点位。首个原版动作成功后才补完。取消动作、点位改变或背包放不下时停止。剥取保持原版流程。");
    ImGui::Separator();
    checkbox_int("E 键加速当前采集动作##quick_gathering_enabled",&s.quick_gathering_enabled);
    key_combo("加速键##quick_gathering_key",&s.quick_gathering_vk);
    ImGui::TextWrapped("按住 E 只加速正在进行的采集动画，默认约 2.5 倍。松开后恢复原速。它不会开始采集，也不会额外消耗采集次数。");
    end_material_card();
}
static void draw_auto_pickup_settings(CrosshairSettings &s){
    draw_section_intro("GATHERING  /  04","自动拾取","进入游戏原版可交互距离后，处理当前选中的有效物品提示。\n");
    begin_material_card("##auto_pickup_state",260,s,.18f);
    draw_card_title("按原版提示判断范围");
    checkbox_int("启用自动拾取##auto_pickup_enabled_detail",&s.auto_pickup_enabled);
    key_combo("模块开关键##auto_pickup_key",&s.auto_pickup_vk);
    ImGui::Separator();
    checkbox_int("怪物掉落##auto_pickup_drops",&s.auto_pickup_drops);
    checkbox_int("痕迹##auto_pickup_tracks",&s.auto_pickup_tracks);
    checkbox_int("采集点与地面物品##auto_pickup_gathering",&s.auto_pickup_gathering);
    checkbox_int("虫点##auto_pickup_insects",&s.auto_pickup_insects);
    ImGui::TextWrapped("只处理游戏已选中、近距离标记有效且类型通过校验的拾取对象。没有扩大吸取半径，也不会自行选取远处物体。");
    ImGui::TextWrapped("营地、帐篷、NPC、机关、剥取及无物品交互保留给原版。每次只处理一个当前提示，失败或未消耗的目标会冷却。");
    ImGui::TextWrapped("一触采集开启时，采集点优先等待手动交互。怪物掉落、痕迹和虫点仍由各分类开关独立控制。");
    end_material_card();
}
static void draw_pouch_settings(CrosshairSettings &s){
    draw_section_intro("ITEMS  /  05","物品箱整理与补充","记录出发时的背包内容，整理多余物品并补回已消耗数量。\n");
    begin_material_card("##pouch_state",220,s,.18f);draw_card_title("模块控制");checkbox_int("启用物品箱整理##pouch_enabled_detail",&s.pouch_enabled);key_combo("恢复快捷键##pouch_key",&s.pouch_vk);ImGui::TextDisabled("Ctrl + 快捷键可重新记录当前物品袋和弹药袋状态");ImGui::Separator();checkbox_int("补回已消耗物品##pouch_refill",&s.pouch_refill);checkbox_int("多余数量送入物品箱##pouch_extras",&s.pouch_send_extras);checkbox_int("同时处理弹药袋##pouch_ammo",&s.pouch_ammo);ImGui::TextColored(ImVec4(.86f,.55f,.18f,1),"该功能会修改物品袋和物品箱内容，建议先备份存档。");end_material_card();
}
static void draw_about(const CrosshairSettings &s){
    begin_material_card("##about_identity",166,s,.30f);ImGui::TextDisabled("HUNTERLINK  /  MHW MOD PLATFORM");ImGui::PushFont(font_page_title);ImGui::Text("猎域中枢");ImGui::PopFont();ImGui::TextDisabled("版本 0.5.9-dev  ·  STRACKER’S LOADER");ImGui::Separator();ImGui::TextWrapped("为《怪物猎人：世界》提供统一的原生模组管理界面，模块开关、参数、快捷键与本地聊天提示集中配置。");end_material_card();
    begin_material_card("##about_runtime",166,s,.14f);draw_card_title("当前已接入");ImGui::BulletText("准星系统  /  DX11 绘制、样式与透明 PNG");ImGui::BulletText("屏幕朝向攻击  /  Stracker 原生逻辑");ImGui::BulletText("一触采集、自动拾取、物品箱整理与补充  /  build 421810 原生模块");ImGui::TextDisabled("三个新模块均带运行时版本检查，失败时自动保持关闭。");end_material_card();
}
static void draw_ui(CrosshairSettings &s){
    draw_crosshair(s);if(!hunterlink_ui_visible())return;if(s.platform.page==3)s.platform.page=4;if(s.platform.page==5)s.platform.page=0;
    ImGuiViewport *vp=ImGui::GetMainViewport();static ImVec2 shell_pos;static bool have_shell_pos=false;
    ImVec2 desired_size(s.platform.panel_width,s.platform.panel_height);
    if(!have_shell_pos){shell_pos=ImVec2(vp->Pos.x+(vp->Size.x-desired_size.x)*.5f,vp->Pos.y+(vp->Size.y-desired_size.y)*.5f);have_shell_pos=true;}
    draw_backdrop(vp,s,shell_pos,desired_size);
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x+vp->Size.x*.5f,vp->Pos.y+vp->Size.y*.5f),ImGuiCond_Appearing,ImVec2(.5f,.5f));
    if(requested_window_size){ImGui::SetNextWindowSize(desired_size,ImGuiCond_Always);requested_window_size=false;}else ImGui::SetNextWindowSize(desired_size,ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(760,560),ImVec2(1700,1200));apply_theme(s);bool opened=true;
    if(!ImGui::Begin("##HUNTERLINK",&opened,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoSavedSettings)){ImGui::End();return;}
    if(!opened){set_menu_visible(false);if(api.notify)api.notify(2);ImGui::End();return;}
    shell_pos=ImGui::GetWindowPos();ImVec4 accent=ui_accent(s.platform.theme);
    const char *page_labels[]={"关于平台","显示","战斗","设置","设置","关于平台","采集与物品"};
    const char *page_hints[]={"版本与平台信息","准星、图片与画面显示","镜头协同与战斗辅助","界面、提示与平台控制","界面、提示与平台控制","版本与平台信息","采集操作与物品管理"};
    ImGui::BeginChild("##sidebar",ImVec2(220,0),ImGuiChildFlags_Borders|ImGuiChildFlags_AlwaysUseWindowPadding,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY()+10);ImVec2 mark=ImGui::GetCursorScreenPos();mark.y+=4;brand_mark(ImGui::GetWindowDrawList(),mark,43,s.platform.theme,s.platform.opacity);ImGui::Dummy(ImVec2(49,48));ImGui::SameLine();ImGui::BeginGroup();ImGui::Text("HUNTERLINK");ImGui::TextDisabled("猎域中枢 / LOCAL");ImGui::EndGroup();
    ImGui::Spacing();ImGui::Separator();ImGui::TextDisabled("  功能空间     /     01—04");ImGui::Spacing();
    const char *category_labels[]={"关于平台","显示","战斗","采集与物品"};
    const char *category_hints[]={"版本与平台信息","准星与画面显示","镜头协同与辅助","采集和物品管理"};
    const int category_pages[]={0,1,2,6};
    for(int i=0;i<4;++i){
        bool active=s.platform.page==category_pages[i];ImVec2 item=ImGui::GetCursorScreenPos();float width=ImGui::GetContentRegionAvail().x;ImVec2 item_size(width,54);
        spatial_chrome::Panel(ImGui::GetWindowDrawList(),item,item_size,16.0f,glass_material(s.platform.theme,s.platform.opacity),s.platform.scale,1.0f,active?.46f:.12f);
        ImGui::InvisibleButton((std::string("##category_")+std::to_string(i)).c_str(),item_size);if(ImGui::IsItemClicked()){s.platform.page=category_pages[i];selected_module=0;}
        ImU32 icon_color=ui_color(active?accent:spatial_theme::Get(s.platform.theme).muted,active?245:205);
        draw_nav_icon(ImGui::GetWindowDrawList(),i,ImVec2(item.x+27,item.y+30),icon_color);
        ImDrawList *d=ImGui::GetWindowDrawList();draw_list_text(d,font_card_title,18.0f,ImVec2(item.x+54,item.y+8),ImGui::GetColorU32(active?ImGuiCol_Text:ImGuiCol_TextDisabled),category_labels[i]);
        draw_list_text(d,font_caption,13.0f,ImVec2(item.x+54,item.y+36),ui_color(spatial_theme::Get(s.platform.theme).muted,210),category_hints[i]);
        draw_list_text(d,font_caption,12.0f,ImVec2(item.x+width-29,item.y+13),ui_color(spatial_theme::Get(s.platform.theme).muted,155),(std::string("0")+std::to_string(i+1)).c_str());
        ImGui::Spacing();
    }
    float bottom_start=ImGui::GetWindowHeight()-263.0f;if(ImGui::GetCursorPosY()<bottom_start)ImGui::SetCursorPosY(bottom_start);
    ImGui::Separator();ImGui::TextDisabled("  背景空间");
    ImVec2 theme_pos=ImGui::GetCursorScreenPos();float sidebar_width=ImGui::GetContentRegionAvail().x;ImVec2 theme_size(sidebar_width,82);
    spatial_chrome::Panel(ImGui::GetWindowDrawList(),theme_pos,theme_size,18.0f,glass_material(s.platform.theme,s.platform.opacity),s.platform.scale,1.0f,.32f);
    ImGui::InvisibleButton("##theme_switch_card",theme_size);
    if(ImGui::IsItemClicked()){s.platform.theme=(s.platform.theme+1)%spatial_theme::Count;}
    if(ImGui::IsItemHovered())ImGui::SetTooltip("点击切换界面主题");
    const auto &selected_theme=spatial_theme::Get(s.platform.theme);ImDrawList *theme_draw=ImGui::GetWindowDrawList();
    draw_list_text(theme_draw,font_caption,13.0f,ImVec2(theme_pos.x+15,theme_pos.y+13),ui_color(selected_theme.muted,235),"当前外观");
    draw_list_text(theme_draw,font_page_title,23.0f,ImVec2(theme_pos.x+15,theme_pos.y+34),ImGui::GetColorU32(ImGuiCol_Text),selected_theme.name);
    draw_list_text(theme_draw,font_caption,13.0f,ImVec2(theme_pos.x+15,theme_pos.y+theme_size.y-23),ui_color(selected_theme.muted,220),"点击切换  /  固定或轮换");
    ImVec2 sun(theme_pos.x+theme_size.x-27,theme_pos.y+35);ImU32 sun_color=ui_color(selected_theme.accent,235);
    theme_draw->AddCircle(sun,6.0f,sun_color,24,1.6f);
    for(int ray=0;ray<8;++ray){float a=ray*3.14159265f/4.0f;ImVec2 p0(sun.x+std::cos(a)*10.0f,sun.y+std::sin(a)*10.0f);ImVec2 p1(sun.x+std::cos(a)*14.0f,sun.y+std::sin(a)*14.0f);theme_draw->AddLine(p0,p1,sun_color,1.5f);}
    ImGui::Spacing();
    bool settings_active=s.platform.page>=4;ImVec2 settings_pos=ImGui::GetCursorScreenPos();ImVec2 settings_size(sidebar_width,52);
    spatial_chrome::Panel(ImGui::GetWindowDrawList(),settings_pos,settings_size,16.0f,glass_material(s.platform.theme,s.platform.opacity),s.platform.scale,1.0f,settings_active?.44f:.10f);
    ImGui::InvisibleButton("##settings_category",settings_size);if(ImGui::IsItemClicked()){s.platform.page=4;selected_module=0;}
    draw_nav_icon(ImGui::GetWindowDrawList(),4,ImVec2(settings_pos.x+26,settings_pos.y+23),ui_color(settings_active?accent:spatial_theme::Get(s.platform.theme).muted,225));
    draw_list_text(ImGui::GetWindowDrawList(),font_card_title,18.0f,ImVec2(settings_pos.x+51,settings_pos.y+4),ImGui::GetColorU32(settings_active?ImGuiCol_Text:ImGuiCol_TextDisabled),"设置");
    draw_list_text(ImGui::GetWindowDrawList(),font_caption,13.0f,ImVec2(settings_pos.x+51,settings_pos.y+30),ui_color(spatial_theme::Get(s.platform.theme).muted,210),"界面布局与平台控制");
    ImGui::Spacing();
    float half=(sidebar_width-8.0f)*.5f;
    if(ImGui::Button("保存",ImVec2(half,28))){if(api.save(&s))status_text=L"所有模块配置已保存。";else status_text=L"保存失败。检查插件目录权限。";}
    ImGui::SameLine();if(ImGui::Button("关闭",ImVec2(half,28))){set_menu_visible(false);if(api.notify)api.notify(2);}
    ImGui::EndChild();
    ImGui::SameLine();ImGui::BeginChild("##content",ImVec2(0,0),0,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
    ImVec2 heading_pos=ImGui::GetCursorScreenPos();float content_width=ImGui::GetContentRegionAvail().x;spatial_chrome::Panel(ImGui::GetWindowDrawList(),heading_pos,ImVec2(content_width,78),18.0f,glass_material(s.platform.theme,s.platform.opacity),s.platform.scale,1.0f,.30f);
    ImGui::BeginChild("##page_heading",ImVec2(0,78),ImGuiChildFlags_AlwaysUseWindowPadding,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
    const char *heading_title=page_labels[s.platform.page<7?s.platform.page:0];const char *heading_hint=page_hints[s.platform.page<7?s.platform.page:0];int page_number=s.platform.page==0?1:s.platform.page==1?2:s.platform.page==2?3:s.platform.page==6?4:5;
    if(selected_module){switch(selected_module){case 1:heading_title="准星系统";heading_hint="样式、颜色、图片和位置参数";break;case 2:heading_title="屏幕朝向攻击";heading_hint="快捷键与攻击触发设置";break;case 3:heading_title="一触采集";heading_hint="模块接入状态";break;case 4:heading_title="自动拾取";heading_hint="模块接入状态";break;case 5:heading_title="物品箱整理与补充";heading_hint="模块接入状态";break;default:selected_module=0;break;}}
    ImGui::PushFont(font_caption);ImGui::TextDisabled("HUNTERLINK   /   PLATFORM   /   %02d",page_number);ImGui::SameLine();ImGui::SetCursorPosX(ImGui::GetWindowWidth()-115);ImGui::TextDisabled("DX11  /  LOCAL");ImGui::PopFont();
    ImGui::PushFont(font_card_title);ImGui::Text("%s",heading_title);ImGui::PopFont();ImGui::SameLine();ImGui::PushFont(font_caption);ImGui::TextDisabled("     %s",heading_hint);ImGui::PopFont();ImGui::EndChild();
    ImVec2 body_pos=ImGui::GetCursorScreenPos();float body_height=ImGui::GetContentRegionAvail().y-72.0f;spatial_chrome::Panel(ImGui::GetWindowDrawList(),body_pos,ImVec2(content_width,body_height),18.0f,glass_material(s.platform.theme,s.platform.opacity),s.platform.scale,1.0f,.18f);
    ImGuiWindowFlags page_body_flags=ImGuiWindowFlags_NoScrollbar;ImGui::BeginChild("##page_body",ImVec2(0,-72),ImGuiChildFlags_Borders|ImGuiChildFlags_AlwaysUseWindowPadding,page_body_flags);
    if(selected_module){if(ImGui::Button("‹ 返回模块列表##module_back"))selected_module=0;ImGui::Spacing();switch(selected_module){case 1:draw_aim(s);break;case 2:draw_combat(s);break;case 3:draw_one_touch_settings(s);break;case 4:draw_auto_pickup_settings(s);break;case 5:draw_pouch_settings(s);break;default:selected_module=0;break;}}
    else switch(s.platform.page){case 0:draw_about(s);break;case 1:case 2:case 6:draw_module_list(s,s.platform.page);break;case 3:case 4:draw_interface(s);break;default:draw_about(s);break;}
    ImGui::EndChild();ImVec2 save_pos=ImGui::GetCursorScreenPos();spatial_chrome::Panel(ImGui::GetWindowDrawList(),save_pos,ImVec2(content_width,60),17.0f,glass_material(s.platform.theme,s.platform.opacity),s.platform.scale,1.0f,.38f);ImGui::BeginChild("##save_bar",ImVec2(0,60),ImGuiChildFlags_AlwaysUseWindowPadding,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::TextDisabled("SYNC  /  LOCAL PROFILE");ImGui::SameLine();ImGui::TextWrapped("%ls",status_text.c_str());ImGui::SameLine(ImGui::GetWindowWidth()-216);
    if(ImGui::Button("保存全部模块配置",ImVec2(194,36))){if(api.save(&s))status_text=L"所有模块配置已保存。";else status_text=L"保存失败。检查插件目录权限。";}
    ImGui::EndChild();ImGui::EndChild();ImVec2 size=ImGui::GetWindowSize();if(!requested_window_size){s.platform.panel_width=size.x;s.platform.panel_height=size.y;}ImGui::End();
}

static bool initialize_imgui(IDXGISwapChain *swap){static LONG com_initialized=0;if(InterlockedCompareExchange(&com_initialized,1,0)==0)CoInitializeEx(nullptr,COINIT_MULTITHREADED);ID3D11Device *next=nullptr;if(FAILED(swap->GetDevice(IID_PPV_ARGS(&next))))return false;if(imgui_ready&&device==next){next->Release();return true;}if(imgui_ready){ImGui_ImplDX11_Shutdown();ImGui_ImplWin32_Shutdown();ImGui::DestroyContext();if(device)device->Release();if(context)context->Release();release_image();imgui_ready=false;}device=next;device->GetImmediateContext(&context);DXGI_SWAP_CHAIN_DESC desc{};if(FAILED(swap->GetDesc(&desc))||!desc.OutputWindow)return false;if(!original_wndproc){game_window=desc.OutputWindow;SetLastError(0);LONG_PTR previous=SetWindowLongPtrW(game_window,GWLP_WNDPROC,(LONG_PTR)game_wndproc);if(!previous)return false;original_wndproc=(WNDPROC)previous;}ImGui::CreateContext();ImGuiIO &io=ImGui::GetIO();io.IniFilename=nullptr;io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;ImFontConfig cfg{};cfg.FontNo=0;const ImWchar *glyphs=io.Fonts->GetGlyphRangesChineseFull();font_caption=io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\msyh.ttc",14,&cfg,glyphs);font_body=io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\msyh.ttc",18,&cfg,glyphs);font_card_title=io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\msyhbd.ttc",21,&cfg,glyphs);font_page_title=io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\msyhbd.ttc",25,&cfg,glyphs);if(!font_body)font_body=io.Fonts->AddFontDefault();if(!font_caption)font_caption=font_body;if(!font_card_title)font_card_title=font_body;if(!font_page_title)font_page_title=font_card_title;io.FontDefault=font_body;if(!ImGui_ImplWin32_Init(game_window)||!ImGui_ImplDX11_Init(device,context))return false;imgui_ready=true;active_swapchain=swap;log_message("HUNTERLINK initialized in the game DX11 render path.");return true;}
static bool render_frame(IDXGISwapChain *swap){if(!initialize_imgui(swap))return false;CrosshairSettings state{};api.read(&state);bool menu_open=hunterlink_ui_visible();ImGuiIO &io=ImGui::GetIO();io.MouseDrawCursor=menu_open;if(menu_open)keep_ui_mouse_unclipped();if(menu_open){QueuedInput local[256];size_t count=0;AcquireSRWLockExclusive(&input_lock);while(input_count&&count<256){local[count++]=input_queue[input_head];input_head=(input_head+1)%256;--input_count;}ReleaseSRWLockExclusive(&input_lock);for(size_t i=0;i<count;++i)ImGui_ImplWin32_WndProcHandler(game_window,local[i].msg,local[i].wparam,local[i].lparam);}else{AcquireSRWLockExclusive(&input_lock);input_head=input_count=0;ReleaseSRWLockExclusive(&input_lock);}io.FontGlobalScale=state.platform.scale;ImGui_ImplDX11_NewFrame();ImGui_ImplWin32_NewFrame();if(menu_open){POINT cursor{};if(GetCursorPos(&cursor)&&ScreenToClient(game_window,&cursor)){io.AddMousePosEvent((float)cursor.x,(float)cursor.y);if(InterlockedCompareExchange(&ui_cursor_sample_logged,1,0)==0){char sample[96];wsprintfA(sample,"UI cursor sample in client coordinates: x=%ld y=%ld.",cursor.x,cursor.y);log_message(sample);}}}ImGui::NewFrame();if(InterlockedExchange(&reload_requested,0)){release_image();load_png(device,state,true);}draw_ui(state);ImGui::Render();if(memcmp(&state,&last_rendered,sizeof(state))!=0){api.commit(&state);last_rendered=state;InterlockedExchange(&menu_key,state.menu_vk);}ID3D11Texture2D *back=nullptr;if(FAILED(swap->GetBuffer(0,IID_PPV_ARGS(&back))))return true;ID3D11RenderTargetView *rtv=nullptr;HRESULT hr=device->CreateRenderTargetView(back,nullptr,&rtv);back->Release();if(FAILED(hr))return true;context->OMSetRenderTargets(1,&rtv,nullptr);ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());rtv->Release();return true;}
static bool input_message(UINT m){return m==WM_MOUSEMOVE||m==WM_MOUSELEAVE||m==WM_LBUTTONDOWN||m==WM_LBUTTONUP||m==WM_LBUTTONDBLCLK||m==WM_RBUTTONDOWN||m==WM_RBUTTONUP||m==WM_RBUTTONDBLCLK||m==WM_MBUTTONDOWN||m==WM_MBUTTONUP||m==WM_MBUTTONDBLCLK||m==WM_XBUTTONDOWN||m==WM_XBUTTONUP||m==WM_XBUTTONDBLCLK||m==WM_MOUSEWHEEL||m==WM_MOUSEHWHEEL||m==WM_CAPTURECHANGED||m==WM_KEYDOWN||m==WM_KEYUP||m==WM_SYSKEYDOWN||m==WM_SYSKEYUP||m==WM_CHAR||m==WM_SETFOCUS||m==WM_KILLFOCUS;}
static LRESULT CALLBACK game_wndproc(HWND w,UINT m,WPARAM a,LPARAM b){int configured_key=(int)InterlockedCompareExchange(&menu_key,0,0);int is_menu_key=a==(WPARAM)configured_key;if(m==WM_KILLFOCUS)InterlockedExchange(&menu_key_down,0);if((m==WM_KEYUP||m==WM_SYSKEYUP)&&is_menu_key)InterlockedExchange(&menu_key_down,0);if((m==WM_KEYDOWN||m==WM_SYSKEYDOWN)&&is_menu_key){if(!(b&(1L<<30))&&InterlockedCompareExchange(&menu_key_down,1,0)==0){bool next=!hunterlink_ui_visible();set_menu_visible(next);if(api.notify)api.notify(next?1:2);}return 0;}if(hunterlink_ui_visible()&&m==WM_MOUSEMOVE&&InterlockedCompareExchange(&ui_mouse_move_logged,1,0)==0)log_message("UI received WM_MOUSEMOVE while the settings panel was open.");if(hunterlink_ui_visible()&&(m==WM_LBUTTONDOWN||m==WM_RBUTTONDOWN||m==WM_MBUTTONDOWN||m==WM_XBUTTONDOWN)&&InterlockedCompareExchange(&ui_mouse_click_logged,1,0)==0)log_message("UI received a mouse-button-down message while the settings panel was open.");if(hunterlink_ui_visible()&&input_message(m)){AcquireSRWLockExclusive(&input_lock);if(input_count==256){input_head=(input_head+1)%256;--input_count;}size_t tail=(input_head+input_count)%256;input_queue[tail]={m,a,b};++input_count;ReleaseSRWLockExclusive(&input_lock);return 1;}return CallWindowProcW(original_wndproc,w,m,a,b);}
static HRESULT STDMETHODCALLTYPE present_hook(IDXGISwapChain *swap,UINT sync,UINT flags){if(!(flags&DXGI_PRESENT_TEST))render_frame(swap);return original_present(swap,sync,flags);}
static bool hook_present(){WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=plugin_module;wc.lpszClassName=L"HunterLinkDX11Probe";RegisterClassW(&wc);HWND win=CreateWindowExW(0,wc.lpszClassName,L"",WS_OVERLAPPED,0,0,32,32,nullptr,nullptr,plugin_module,nullptr);if(!win)return false;DXGI_SWAP_CHAIN_DESC desc{};desc.BufferCount=1;desc.BufferDesc.Width=32;desc.BufferDesc.Height=32;desc.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.OutputWindow=win;desc.SampleDesc.Count=1;desc.Windowed=TRUE;desc.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;IDXGISwapChain *probe=nullptr;ID3D11Device *d=nullptr;ID3D11DeviceContext *ctx=nullptr;D3D_FEATURE_LEVEL level;D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_0,D3D_FEATURE_LEVEL_10_1,D3D_FEATURE_LEVEL_10_0};HRESULT hr=D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,3,D3D11_SDK_VERSION,&desc,&probe,&d,&level,&ctx);if(FAILED(hr))hr=D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,levels,3,D3D11_SDK_VERSION,&desc,&probe,&d,&level,&ctx);bool okay=false;if(SUCCEEDED(hr)&&probe){void **vtable=*reinterpret_cast<void***>(probe);MH_STATUS a=MH_CreateHook(vtable[8],(void*)present_hook,(void**)&original_present);MH_STATUS b=a==MH_OK?MH_EnableHook(vtable[8]):a;okay=a==MH_OK&&b==MH_OK;}if(ctx)ctx->Release();if(d)d->Release();if(probe)probe->Release();DestroyWindow(win);UnregisterClassW(wc.lpszClassName,plugin_module);if(okay)hook_cursor_position_api();return okay;}
extern "C" int hunterlink_ui_start(HMODULE module,const HunterLinkUiApi *callbacks){plugin_module=module;api=*callbacks;wchar_t path[32768];DWORD n=GetModuleFileNameW(module,path,32768);if(!n||n>=32760)return 0;plugin_directory=path;CrosshairSettings initial{};api.read(&initial);InterlockedExchange(&menu_key,initial.menu_vk);size_t slash=plugin_directory.find_last_of(L"\\/");if(slash!=std::wstring::npos)plugin_directory.resize(slash);return hook_present()?1:0;}
extern "C" int hunterlink_ui_visible(void){return InterlockedCompareExchange(&menu_visible,0,0)!=0;}
extern "C" void hunterlink_ui_set_visible(int visible){set_menu_visible(visible!=0);}
extern "C" void hunterlink_ui_request_toggle(void){InterlockedExchange(&toggle_requested,1);}
extern "C" void hunterlink_ui_set_menu_key(int vk){InterlockedExchange(&menu_key,vk);}
extern "C" void hunterlink_ui_reload_image(void){InterlockedExchange(&reload_requested,1);}
