#pragma once
#include "pictures.hpp"
#include <gdiplus.h>
#include <dwmapi.h>

namespace sj {
namespace ink {
constexpr COLORREF paper=RGB(255,255,255), panel=RGB(247,249,250), canvas=RGB(244,247,248),
    rule=RGB(226,232,235), border=RGB(208,218,222), dark=RGB(24,38,43),
    muted=RGB(89,106,116), soft=RGB(104,119,129), accent=RGB(0,112,96),
    strong=RGB(0,88,77), mint=RGB(228,245,240), hover=RGB(238,243,244),
    dim=RGB(143,156,165), amber=RGB(153,82,12), red=RGB(174,48,52),
    selected=RGB(237,248,245), field=RGB(242,245,246), faint=RGB(117,132,141),
    focus=RGB(216,241,234), blush=RGB(255,235,235);
}
inline int width(RECT r){return int(r.right-r.left);}
inline int height(RECT r){return int(r.bottom-r.top);}
inline RECT rect(int x,int y,int w,int h){return {x,y,x+w,y+h};}
inline RECT inset(RECT r,int x,int y){InflateRect(&r,-x,-y);return r;}
inline RECT middle(RECT r,int w,int h){
    return rect(r.left+(width(r)-w)/2,r.top+(height(r)-h)/2,w,h);
}
inline int bound(int n,int lo,int hi){return std::max(lo,std::min(hi,n));}
inline void fill(HDC dc,RECT rc,COLORREF color) {
    auto brush=static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc,color);
    FillRect(dc,&rc,brush);
}
inline void frame(HDC dc,RECT rc,COLORREF color) {
    SetDCBrushColor(dc,color);
    FrameRect(dc,&rc,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}
inline void rounded(HDC dc,RECT rc,int radius,COLORREF color,COLORREF edge=CLR_INVALID,float thickness=1) {
    using namespace Gdiplus;
    if (width(rc)<=0 || height(rc)<=0) return;
    if (radius<1) {fill(dc,rc,color); if(edge!=CLR_INVALID) frame(dc,rc,edge);return;}
    const float x=rc.left+thickness/2, y=rc.top+thickness/2;
    const float w=width(rc)-thickness,h=height(rc)-thickness;
    const float d=std::max(1.f,std::min({radius*2.f,w,h}));
    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    GraphicsPath p;
    p.AddArc(x,y,d,d,180,90); p.AddArc(x+w-d,y,d,d,270,90);
    p.AddArc(x+w-d,y+h-d,d,d,0,90); p.AddArc(x,y+h-d,d,d,90,90); p.CloseFigure();
    Color c; c.SetFromCOLORREF(color);
    SolidBrush b(c);
    g.FillPath(&b,&p);
    if (edge!=CLR_INVALID) { c.SetFromCOLORREF(edge); Pen pen(c,thickness); g.DrawPath(&pen,&p); }
}
inline void dot(HDC dc,RECT rc,COLORREF color) {
    Gdiplus::Graphics g(dc); g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::Color c; c.SetFromCOLORREF(color); Gdiplus::SolidBrush brush(c);
    g.FillEllipse(&brush,INT(rc.left),INT(rc.top),width(rc),height(rc));
}
// A landscape folder remains distinct from the portrait document icon at 16 px.
inline void folderGlyph(HDC dc,RECT r,int size,COLORREF color) {
    using namespace Gdiplus;
    auto area=middle(r,size,size);
    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.TranslateTransform(REAL(area.left),REAL(area.top));
    g.ScaleTransform(size/24.f,size/24.f);
    Color ink;ink.SetFromCOLORREF(color);
    Pen pen(ink,1.65f);
    pen.SetLineJoin(LineJoinRound);
    GraphicsPath path;
    path.StartFigure();
    path.AddLine(4.f,4.f,9.f,4.f);
    path.AddLine(9.f,4.f,12.f,7.f);
    path.AddLine(12.f,7.f,20.f,7.f);
    path.AddArc(18.f,7.f,4.f,4.f,270.f,90.f);
    path.AddArc(18.f,16.f,4.f,4.f,0.f,90.f);
    path.AddArc(2.f,16.f,4.f,4.f,90.f,90.f);
    path.AddArc(2.f,4.f,4.f,4.f,180.f,90.f);
    path.CloseFigure();
    g.DrawPath(&pen,&path);
    g.DrawLine(&pen,2.f,10.f,22.f,10.f);
}
inline void label(HDC dc,RECT rc,const wstring& str,HFONT font,COLORREF color,UINT align=DT_LEFT) {
    auto old=SelectObject(dc,font);
    SetTextColor(dc,color); SetBkMode(dc,TRANSPARENT);
    DrawTextW(dc,str.c_str(),int(str.size()),&rc,DT_NOPREFIX|DT_VCENTER|DT_END_ELLIPSIS|DT_SINGLELINE|align);
    SelectObject(dc,old);
}
inline int measure(HDC dc,const wstring& s,HFONT font) {
    auto old=SelectObject(dc,font);
    SIZE size{}; GetTextExtentPoint32W(dc,s.c_str(),int(s.size()),&size);
    SelectObject(dc,old); return int(size.cx);
}
inline void blit(HDC dc,RECT r,const Picture& pic) {
    if (pic.pixels.empty()) return;
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
    info.bmiHeader.biWidth=pic.width; info.bmiHeader.biHeight=-LONG(pic.height);
    int old=SetStretchBltMode(dc,HALFTONE);
    POINT saved{}; SetBrushOrgEx(dc,0,0,&saved);
    StretchDIBits(dc,r.left,r.top,width(r),height(r),0,0,pic.width,pic.height,
                  pic.pixels.data(),&info,DIB_RGB_COLORS,SRCCOPY);
    SetStretchBltMode(dc,old); SetBrushOrgEx(dc,saved.x,saved.y,nullptr);
}
struct PaintBuffer {
    HDC dst,dc;
    HBITMAP bitmap=nullptr;
    HGDIOBJ old=nullptr;
    RECT rc;
    PaintBuffer(HDC target,RECT area) :dst(target),dc(CreateCompatibleDC(target)),rc(area) {
        if(dc && width(rc)>0 && height(rc)>0) bitmap=CreateCompatibleBitmap(target,width(rc),height(rc));
        if(!bitmap) { if(dc) DeleteDC(dc); dc=target; return; }
        old=SelectObject(dc,bitmap);
        SetViewportOrgEx(dc,-rc.left,-rc.top,nullptr);
    }
    ~PaintBuffer(){
        if(!bitmap) return;
        BitBlt(dst,rc.left,rc.top,width(rc),height(rc),dc,rc.left,rc.top,SRCCOPY);
        SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
    }
};
struct Fonts {
    int dpi=96;
    HFONT small=nullptr, normal=nullptr, bold=nullptr, title=nullptr, text=nullptr, key=nullptr,
        symbol=nullptr, mini=nullptr, big=nullptr;
    int px(int unit)const { return MulDiv(unit,dpi,96); }
    HFONT make(int size,int weight,const wchar_t* family=L"Microsoft YaHei UI")const {
        return CreateFontW(-px(size),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,family);
    }
    void clear() {
        for(auto p:{small,normal,bold,title,text,key,symbol,mini,big}) if(p) DeleteObject(p);
    }
    void reset(int newDpi) {
        clear(); dpi=newDpi;
        small=make(12,400); normal=make(14,400); bold=make(14,700); title=make(16,700);
        text=make(16,400); key=make(13,500,L"Segoe UI");
        symbol=make(17,400,L"Segoe MDL2 Assets"); mini=make(14,400,L"Segoe MDL2 Assets");
        big=make(26,400,L"Segoe MDL2 Assets");
    }
    ~Fonts(){clear();}
};
namespace glyph {
constexpr auto search=L"\uE721", copy=L"\uE8C8", star=L"\uE734", starOn=L"\uE735", folder=L"\uE8B7",
    settings=L"\uE713", more=L"\uE712", clear=L"\uE711", photo=L"\uEB9F", text=L"\uE8D2",
    back=L"\uE72B", ok=L"\uE73E", save=L"\uE74E", expand=L"\uE740", shrink=L"\uE73F",
    pause=L"\uE769", play=L"\uE768", alert=L"\uE7BA", history=L"\uE81C", find=L"\uE773",
    up=L"\uE70E", down=L"\uE70D", enter=L"\uE751", trash=L"\uE74D", forward=L"\uE76C";
}
inline UINT dpiFor(HWND hwnd) {
    using Function=UINT(WINAPI*)(HWND);
    static auto fn=reinterpret_cast<Function>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow")));
    if(fn){auto dpi=fn(hwnd);if(dpi) return dpi;}
    HDC dc=GetDC(hwnd); auto dpi=GetDeviceCaps(dc,LOGPIXELSX); ReleaseDC(hwnd,dc);
    return dpi>0?UINT(dpi):96;
}
struct GdiSession {
    ULONG_PTR token=0;
    GdiSession() {
        Gdiplus::GdiplusStartupInput input;
        if(Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok) token=0;
    }
    ~GdiSession() { if(token) Gdiplus::GdiplusShutdown(token); }
};
} // namespace sj
