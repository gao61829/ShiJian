#include "app.hpp"
#include <psapi.h>
#include <cstdio>
#include <stdexcept>

using namespace sj;
static int checks=0;
#define VERIFY(cond) do{ if(!(cond)) { fprintf(stderr,"FAIL %d: %s (Windows %lu)\n",__LINE__,#cond,GetLastError()); throw std::runtime_error(#cond); } ++checks; }while(false)
static wstring absolute(const wstring& file) {
    wchar_t path[32768]{};
    VERIFY(GetFullPathNameW(file.c_str(),DWORD(std::size(path)),path,nullptr));
    return path;
}
static void isolate() {
    // Nothing is shown on the user's desktop. Abort before UI or clipboard setup on isolation failure.
    HWINSTA isolated=CreateWindowStationW(nullptr,0,WINSTA_ALL_ACCESS,nullptr);
    VERIFY(isolated && SetProcessWindowStation(isolated));
    HDESK desktop=CreateDesktopW(L"ShiJianTesting",nullptr,nullptr,0,GENERIC_ALL,nullptr);
    VERIFY(desktop && SetThreadDesktop(desktop));
    VERIFY(GetProcessWindowStation()==isolated);
}
static void timedFile(const wstring& source,const wstring& dest,Int when) {
    VERIFY(CopyFileW(source.c_str(),dest.c_str(),TRUE));
    UniqueHandle f(CreateFileW(dest.c_str(),FILE_WRITE_ATTRIBUTES,0,nullptr,OPEN_EXISTING,0,nullptr));
    VERIFY(f.h!=INVALID_HANDLE_VALUE);
    FILETIME t=fileTime(when);
    VERIFY(SetFileTime(f.h,nullptr,nullptr,&t));
}
static void seed(const wstring& root, bool many) {
    Settings s;s.customFolder=join(root,L"示例截图");
    History db;db.open(root);
    VERIFY(CreateDirectoryW(s.customFolder.c_str(),nullptr));
    db.configure(s);
    auto put=[&](const wchar_t* filename,const wchar_t* name,Int minutes){
        timedFile(wstring(L"build\\fixtures\\")+filename,join(s.customFolder,name),now()-minutes*60*Second);
    };
    put(L"chart.png",L"阅读统计 · 本周.png",1);
    put(L"map.png",L"周末骑行路线.png",28);
    put(L"code.png",L"屏幕截图 1028.png",47);
    put(L"table.png",L"项目清单.png",73);
    put(L"wide.png",L"4K 表格.png",121);
    if(many) {
        auto origin=join(root,L"base.png");
        VERIFY(CopyFileW(L"build\\fixtures\\table.png",origin.c_str(),TRUE));
        for(int i=0;i<544;++i) {
            auto path=join(s.customFolder,L"测试图片 "+to_wstring(i)+L".png");
            VERIFY(CreateHardLinkW(path.c_str(),origin.c_str(),nullptr));
        }
    }
    auto add=[&](const wstring& text,int minutes) {
        Capture c{Format::Text,now()-minutes*60*Second,byteString(text)};
        db.add(c,s.limit);
    };
    add(L"下次读书会的讨论提纲\n\n1. 分享本周读到的一个好故事。\n2. 交换各自做的读书笔记。\n3. 选出下个月的共读书目。\n\n周六下午两点，图书馆二楼。",9);
    add(L"https://github.com/hluk/CopyQ",34);
    add(L"会议纪要已整理好，附件是更新后的项目清单。",57);
    add(L"Win + Shift + S  快速截图",88);
    add(L"取色记录   #007669",102);
    add(L"function listRecent(entries) {\n  return entries.slice(0, 20)\n}",111);
    if(many) for(int i=0;i<194;++i) add(L"示例记录 "+to_wstring(i),220+i);
    for(auto const& e:db.list(s).entries)
        if(e.matches(0,L"读书会") || e.matches(0,L"骑行路线")) db.star(e,true,s.limit);
}
struct UsageSample {
    PROCESS_MEMORY_COUNTERS_EX m{};
    DWORD gdi=0,user=0;Int cpu=0;
    UsageSample() {
        auto p=GetCurrentProcess();
        GetProcessMemoryInfo(p,(PROCESS_MEMORY_COUNTERS*)&m,sizeof(m));
        gdi=GetGuiResources(p,GR_GDIOBJECTS);user=GetGuiResources(p,GR_USEROBJECTS);
        FILETIME creation,exit,kernel,time;
        GetProcessTimes(p,&creation,&exit,&kernel,&time);cpu=ticks(kernel)+ticks(time);
    }
    void print(const char* scenario)const {
        printf("%s: ws=%.2f MiB private=%.2f MiB peak=%.2f MiB gdi=%lu user=%lu\n",scenario,
                double(m.WorkingSetSize)/MiB,double(m.PrivateUsage)/MiB,double(m.PeakWorkingSetSize)/MiB,gdi,user);
        fflush(stdout);
    }
};
static void pump(App& a,int ms,const std::function<bool()>& done={}) {
    auto end=GetTickCount64()+ms;
    while (GetTickCount64()<end) {
        MSG m{};
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){
            if(m.message==WM_QUIT) throw std::runtime_error("unexpected shutdown");
            if(!a.pretranslate(m)){ TranslateMessage(&m);DispatchMessageW(&m); }
            if(GetTickCount64()>=end)break;
        }
        if(a.failed) throw Failure(a.notice);
        if(done && done()) return;
        DWORD n=a.watching==INVALID_HANDLE_VALUE?0:1;
        auto res=MsgWaitForMultipleObjectsEx(n,n?&a.watching:nullptr,10,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if(n && res==WAIT_OBJECT_0) {
            if(!FindNextChangeNotification(a.watching)) a.stopWatching();
            a.delay(FolderDelay,330);
        }
    }
    if(done && !done()) throw Failure(L"测试超时 · "+a.notice+L" / "+a.imageError);
}
static void resize(App& a,int w,int h,int dpi=96) {
    a.scale(dpi);
    RECT frame{};GetWindowRect(a.window,&frame);auto client=a.client();
    VERIFY(SetWindowPos(a.window,nullptr,15,15,w+width(frame)-width(client),h+height(frame)-height(client),
                        SWP_NOZORDER|SWP_NOACTIVATE));
    a.position();
    RedrawWindow(a.window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    pump(a,235);
}
static void expose(App& a) {
    a.show();
    ShowWindow(a.window,SW_SHOWNOACTIVATE);
    // Some noninteractive process launchers supply SW_HIDE as STARTUPINFO's
    // first-show override. It must not hide the window on our private desktop.
    if(!(GetWindowLongW(a.window,GWL_STYLE)&WS_VISIBLE))ShowWindow(a.window,SW_SHOWNOACTIVATE);
    SetFocus(a.search);
    UpdateWindow(a.window);
}
static void dismiss(App& a) {
    ShowWindow(a.window,SW_HIDE);
    a.hide(false);
}
static void render(App& a,const wchar_t* name) {
    pump(a,135);
    auto r=a.client();auto w=width(r),h=height(r);
    VERIFY(w>0 && h>0);
    HDC desktop=GetDC(a.window);
    HDC buffer=CreateCompatibleDC(desktop);
    BITMAPINFO data{};
    data.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);data.bmiHeader.biWidth=w;data.bmiHeader.biHeight=-h;
    data.bmiHeader.biPlanes=1;data.bmiHeader.biBitCount=32;data.bmiHeader.biCompression=BI_RGB;
    void* raw=nullptr;
    HBITMAP bmp=CreateDIBSection(desktop,&data,DIB_RGB_COLORS,&raw,nullptr,0);
    VERIFY(bmp && raw && buffer);
    auto old=SelectObject(buffer,bmp);
    RedrawWindow(a.window,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
    // An isolated desktop is not on screen. Ask the parent and its actual native
    // controls to draw their own client areas, using the measured Windows positions.
    int pristine=SaveDC(buffer);
    SendMessageW(a.window,WM_PRINTCLIENT,WPARAM(buffer),PRF_CLIENT|PRF_ERASEBKGND);
    RestoreDC(buffer,pristine);
    for(HWND child=GetWindow(a.window,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)) {
        if(!(GetWindowLongW(child,GWL_STYLE)&WS_VISIBLE)) continue;
        RECT r{};
        GetWindowRect(child,&r);
        MapWindowPoints(nullptr,a.window,reinterpret_cast<POINT*>(&r),2);
        int saved=SaveDC(buffer);
        IntersectClipRect(buffer,r.left,r.top,r.right,r.bottom);
        SetViewportOrgEx(buffer,r.left,r.top,nullptr);
        VERIFY(width(r)>10 && height(r)>10 && r.left>=0 && r.top>=0 && r.right<=w && r.bottom<=h);
        SendMessageW(child,WM_PRINTCLIENT,WPARAM(buffer),PRF_CLIENT|PRF_ERASEBKGND);
        RestoreDC(buffer,saved);
    }
    GdiFlush();
    Picture p;p.allocate(w,h);
    memcpy(p.pixels.data(),raw,p.pixels.size());
    for (size_t i=3;i<p.pixels.size();i+=4) p.pixels[i]=255;
    SelectObject(buffer,old);DeleteObject(bmp);DeleteDC(buffer);ReleaseDC(a.window,desktop);
    Pictures pictures;
    savePng(wstring(L"verification\\")+name+L".png",pictures.encode(p));
    printf("Rendered %dx%d (dpi %d)\n",w,h,a.fonts.dpi);
}
static void press(App& a,int key,HWND target=nullptr) {
    MSG msg{};msg.message=WM_KEYDOWN;msg.hwnd=target?target:a.search;msg.wParam=key;
    VERIFY(a.pretranslate(msg));
    pump(a,30);
}
static void button(App& a,int id) {
    SendMessageW(a.buttons[id],BM_CLICK,0,0);
    pump(a,55);
}
static void waitImage(App& a) {
    pump(a,5000,[&]{return !a.loading && (a.preview || !a.imageError.empty());});
    if(!a.imageError.empty()) throw Failure(a.imageError);
    pump(a,180);
}
#include "drag.inl"
#include "stream.inl"
static void exercise(App& a,const wstring& root) {
    pump(a,5000,[&]{return a.ready;});
    VERIFY(a.listening);
    expose(a);
    resize(a,884,574);
    pump(a,5000,[&]{return a.listed && a.cache.size()>=3;});
    VERIFY(a.entries.size()==11 && a.folderCount==5 && !a.preview && a.onBoard());
    render(a,L"history");
    stream_tests::mixed(a);
    SendMessageW(a.window,WM_MOUSEWHEEL,MAKEWPARAM(0,-WHEEL_DELTA),0);
    pump(a,85);
    VERIFY(a.stream.y>0);
    button(a,Images);waitImage(a);
    VERIFY(a.preview && a.preview->originalWidth==1200);
    render(a,L"images");
    drag_tests::originals(a,root);
    a.command(CopyFileItem);
    {
        ClipLock lock(a.window);
        VERIFY(lock.acquired && IsClipboardFormatAvailable(CF_HDROP));
        wchar_t file[2048]{};
        auto data=(HDROP)GetClipboardData(CF_HDROP);
        VERIFY(data && DragQueryFileW(data,0,file,2048)>0 && a.selected()->path==file);
        GlobalView effect(RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT));
        DWORD action=0;
        VERIFY(effect.length>=4);memcpy(&action,effect.bytes,4);
        VERIFY(action==DROPEFFECT_COPY);
    }
    a.notice.clear();
    button(a,Expand);
    waitImage(a);
    VERIFY(a.expanding && a.preview->width<1200 && a.preview->originalWidth==1200);
    a.zoomBy(1.45);
    SendMessageW(a.window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(380,304));
    SendMessageW(a.window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(430,310));
    SendMessageW(a.window,WM_LBUTTONUP,0,MAKELPARAM(430,310));
    VERIFY(a.zoomed && a.pan.x!=0);
    // Wait for the resized WIC frame instead of recording the transient stretch
    // shown while the user is still turning the wheel.
    pump(a,5000,[&]{return a.preview && std::abs(int(a.preview->width)-width(a.imageBox()))<=1;});
    render(a,L"zoom");
    press(a,VK_ESCAPE,a.window);
    VERIFY(!a.expanding);
    button(a,Texts);
    stream_tests::texts(a);
    SetWindowTextW(a.search,L"读书");
    pump(a,135);
    VERIFY(a.filtered.size()==1 && a.current==0);
    render(a,L"search");
    stream_tests::click(a,0,Part::Copy);
    Clipboard reader;
    Capture data;
    HWND other=CreateWindowW(L"STATIC",L"fixture",0,0,0,2,2,HWND_MESSAGE,nullptr,nullptr,nullptr);
    VERIFY(other && reader.read(other,Settings{},data)==Clipboard::Collected);
    VERIFY(wideString(data.data)==a.selected()->text);
    VERIFY(a.visible);
    SetWindowTextW(a.search,L"这是一条找不到的示例");
    pump(a,150);
    VERIFY(a.filtered.empty() && !a.selected());
    a.notice.clear();render(a,L"no-match");
    press(a,VK_ESCAPE);
    VERIFY(a.filtered.size()==6 && a.query.empty());
    button(a,Favorites);
    VERIFY(a.filtered.size()==2 && a.tab==3);
    render(a,L"favorites");
    stream_tests::click(a,0,Part::Favorite);
    pump(a,5000,[&] {return !a.loading && a.filtered.size()==1;});
    VERIFY(a.selected() && a.selected()->image);
    button(a,Images);waitImage(a);
    VERIFY(a.filtered.size()==5 && a.tab==1);
    a.notice.clear();
    resize(a,678,432);waitImage(a);
    render(a,L"compact");
    resize(a,408,510);waitImage(a);
    render(a,L"images-narrow");
    resize(a,1326,861,144);waitImage(a);
    render(a,L"hidpi");
    resize(a,884,574);
    button(a,Record);
    VERIFY(a.opts.paused);
    button(a,Record);VERIFY(!a.opts.paused);
    button(a,Images);waitImage(a);
    button(a,Primary);
    pump(a,5000,[&]{return !a.copying;});
    VERIFY(reader.read(other,Settings{},data)==Clipboard::Collected && data.format==Format::Dib);
    VERIFY(Picture::fromDib(data.data).width==1200);
    auto before=a.entries.size();
    auto path=join(join(root,L"示例截图"),L"实时截图.png");
    timedFile(L"build\\fixtures\\code.png",path,now());
    pump(a,4000,[&]{return a.entries.size()==before+1;});
    VERIFY(a.entries.size()==before+1);
    button(a,All);
    auto external=L"中文复制样例 · 123";
    Clipboard sender;
    Outgoing copied;copied.text=external;
    VERIFY(sender.publish(other,copied));
    pump(a,5000,[&]{return a.entries.size()==before+2;});
    VERIFY(a.entries.front().text==external);
    press(a,VK_RETURN);
    pump(a,150);
    VERIFY(!a.visible && !a.preview && a.cache.empty() && a.entries.empty());
    expose(a);
    pump(a,5000,[&]{return a.listed;});
    VERIFY(a.selected() && a.selected()->text==external);
    button(a,Record);pump(a,60); a.notice.clear();render(a,L"paused");
    button(a,Record);pump(a,60);
    button(a,Images);waitImage(a);
    const auto bad=join(join(root,L"示例截图"),L"正在写入的截图.png");
    {
        UniqueHandle f(CreateFileW(bad.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
        DWORD written=0;
        VERIFY(f.h!=INVALID_HANDLE_VALUE && WriteFile(f.h,"pending",7,&written,nullptr));
    }
    pump(a,5000,[&]{return !a.imageError.empty();});
    VERIFY(!a.preview);
    {
        drag_tests::FakeLoop loop(a);
        drag_tests::drag(a.window,a.layout.view.left+50,a.layout.view.top+50);
        VERIFY(drag_tests::observed.calls==0 && a.noticeColor==ink::red);
        loop.verifyUnchanged();
    }
    a.notice.clear();render(a,L"invalid");
    VERIFY(windowText(a.buttons[Primary])==L"重新读取");
    button(a,Primary);
    pump(a,3000,[&]{return !a.imageError.empty();});
    VERIFY(CopyFileW(L"build\\fixtures\\map.png",bad.c_str(),FALSE));
    {
        UniqueHandle f(CreateFileW(bad.c_str(),FILE_WRITE_ATTRIBUTES,0,nullptr,OPEN_EXISTING,0,nullptr));
        FILETIME mt=fileTime(now());
        VERIFY(f.h!=INVALID_HANDLE_VALUE && SetFileTime(f.h,nullptr,nullptr,&mt));
    }
    pump(a,5000,[&]{return a.preview && a.preview->originalWidth==1180 && a.imageError.empty();});
    VERIFY(a.preview && windowText(a.buttons[Primary])==L"复制图片");
    render(a,L"recovered");
    {
        drag_tests::FakeLoop loop(a);
        drag_tests::drag(a.window,a.layout.view.left+50,a.layout.view.top+50);
        VERIFY(drag_tests::observed.calls==1 && drag_tests::observed.ok && drag_tests::observed.path==bad);
        loop.verifyUnchanged();
    }
    a.command(ClearQuery);
    button(a,Texts);
    VERIFY(a.selected() && !a.selected()->image);
    a.command(ToggleText);VERIFY(!a.opts.text);
    a.command(ToggleText);VERIFY(a.opts.text);
    auto n=a.entries.size();
    button(a,Record);
    copied.text=L"暂停期间的内容不得写入";
    VERIFY(sender.publish(other,copied));
    pump(a,100);
    button(a,Record);
    a.reload();
    pump(a,2000,[&]{return !a.loading;});
    VERIFY(a.entries.size()==n);
    // Collect new content while hidden and ensure app-originated copies are ignored.
    dismiss(a);
    for(int i=0;i<25;++i) {
        copied.text=L"连续复制样例 "+to_wstring(i);
        VERIFY(sender.publish(other,copied));
        pump(a,12);
    }
    Outgoing screen;
    Pictures pix;
    auto chart=pix.file(L"build\\fixtures\\chart.png");
    screen.png=pix.encode(chart);
    screen.dib=chart.dib();
    VERIFY(sender.publish(other,screen));
    pump(a,140);
    expose(a);
    pump(a,5000,[&]{return a.listed && !a.loading;});
    VERIFY(a.tab==2 && a.selected() && a.selected()->text==L"连续复制样例 24");
    button(a,All);
    VERIFY(a.entries.size()==n+26 && a.selected()->id && a.selected()->image);
    VERIFY(a.entries.at(1).text==L"连续复制样例 24" && a.entries.at(25).text==L"连续复制样例 0");
    stream_tests::clipboardImage(a);
    button(a,Images);waitImage(a);
    drag_tests::clipboardOnly(a,root);
    a.copy(true);
    pump(a,5000,[&]{return !a.visible;});
    VERIFY(reader.read(other,Settings{},data)==Clipboard::Collected && data.format==Format::Png);
    VERIFY(pix.png(data.data).pixels==chart.pixels);
    expose(a);pump(a,5000,[&]{return a.listed;});
    VERIFY(a.entries.size()==n+26);
    stream_tests::mutations(a,other);
    DestroyWindow(other);
    dismiss(a);
}
static void emptyAndShortcuts() {
    const auto root=absolute(L"build\\ui-"+to_wstring(GetCurrentProcessId())+L"-"+to_wstring(now()));
    {
        History db;db.open(root);
        Settings settings; settings.customFolder=join(root,L"空截图目录");
        VERIFY(CreateDirectoryW(settings.customFolder.c_str(),nullptr));
        db.configure(settings);
    }
    App a;
    a.start(root,true,true);
    try {
        pump(a,3000,[&]{return a.ready;});
        expose(a);
        resize(a,884,574);
        pump(a,3000,[&]{return a.listed;});
        VERIFY(!a.selected() && a.entries.empty() && !a.folderMissing);
        render(a,L"empty");
        button(a,Favorites);
        VERIFY(a.tab==3 && !a.selected());
        dismiss(a);
        SendMessageW(a.window,WM_HOTKEY,HotkeyId,MAKELPARAM(MOD_CONTROL|MOD_SHIFT,VK_SPACE));
        VERIFY(a.visible);
        press(a,VK_ESCAPE);
        VERIFY(!a.visible);
        a.worker.deliver([&a]{a.shutdown();PostQuitMessage(0);});
        VERIFY(a.loop()==0);
    } catch(...) {a.shutdown();throw;}
}
// Global hotkeys require an interactive window station. This short-lived probe
// creates message-only targets. It never starts the collector or reads the clipboard.
static void probeShortcuts() {
    HWND target=CreateWindowW(L"STATIC",L"Hotkey probe",0,0,0,1,1,HWND_MESSAGE,nullptr,nullptr,nullptr);
    HWND other=CreateWindowW(L"STATIC",L"Other hotkey",0,0,0,1,1,HWND_MESSAGE,nullptr,nullptr,nullptr);
    VERIFY(target && other);
    App a,otherApp;
    a.window=target;otherApp.window=other;
    int available=0;
    for(int i=0;i<3;++i) {
        a.opts.hotkey=i;a.bindKey(false);
        auto err=GetLastError();
        if(a.hotkey) {
            otherApp.opts.hotkey=i;otherApp.bindKey(true);
            bool conflict=!otherApp.hotkey && contains(otherApp.notice,L"占用");
            if(otherApp.hotkey) UnregisterHotKey(other,HotkeyId);
            VERIFY(UnregisterHotKey(target,HotkeyId));
            a.hotkey=false;
            VERIFY(conflict);
            ++available;
            printf("Hotkey %d: available, conflict and immediate release verified\n",i);
        } else printf("Hotkey %d: unavailable (%lu)\n",i,err);
    }
    DestroyWindow(target);DestroyWindow(other);
    VERIFY(available>0);
}
static void benchmark(App& a) {
    pump(a,5000,[&]{return a.ready;});
    resize(a,884,574);
    UsageSample().print("Initialized, panel hidden");
    auto t=GetTickCount64();
    expose(a);
    pump(a,9000,[&]{return a.listed;});
    auto listReady=GetTickCount64();
    VERIFY(a.folderCount==549 && a.entries.size()==749);
    pump(a,9000,[&]{return a.cache.size()>=2;});
    printf("549 files + 200 text: board %llu ms, visible thumbnails %llu ms\n",listReady-t,GetTickCount64()-t);
    pump(a,400);
    UsageSample baseline;
    baseline.print("Mixed board ready");
    stream_tests::many(a);
    button(a,All);
    for(int i=0;i<48;++i) {
        auto index=(i*17+8)%int(a.filtered.size());
        a.select(index);
        pump(a,40);
    }
    pump(a,450);
    UsageSample scrolled;scrolled.print("After scrolling");
    VERIFY(a.cache.size()<=32);
    printf("Thumbnails: %zu\n",a.cache.size());
    button(a,Images);
    SetWindowTextW(a.search,L"4K");
    pump(a,5000,[&]{return a.filtered.size()==1 && a.preview && a.preview->originalWidth==3840;});
    pump(a,300);
    UsageSample().print("4K fit to panel");
    a.expanded(true);
    pump(a,7000,[&]{return a.preview && a.preview->width>500 && a.preview->width<1000;});
    pump(a,300);
    UsageSample().print("4K expanded, fit");
    SendMessageW(a.window,WM_LBUTTONDBLCLK,MK_LBUTTON,MAKELPARAM(230,180));
    pump(a,7000,[&]{return a.preview && a.preview->width==3840;});
    UsageSample().print("4K at 100%");
    SendMessageW(a.window,WM_LBUTTONDBLCLK,MK_LBUTTON,MAKELPARAM(230,180));
    pump(a,7000,[&]{return a.preview && a.preview->width<1000;});
    pump(a,200);
    UsageSample().print("4K back to fit");
    dismiss(a);
    pump(a,450);
    UsageSample closed;
    closed.print("Hidden after zoom");
    VERIFY(!a.preview && a.cache.empty() && a.entries.empty() && a.watching==INVALID_HANDLE_VALUE);
    for (int i=0;i<8;++i) {
        expose(a);
        if(a.tab!=0)button(a,All);
        pump(a,7000,[&]{return a.listed && a.cache.size()>=2;});dismiss(a);pump(a,135);
    }
    UsageSample idle;
    idle.print("Hidden after 8 more cycles");
    VERIFY(idle.gdi<=baseline.gdi+10 && idle.user<=baseline.user+8);
    // The message loop has no work while hidden; wait for a real event or timeout.
    auto start=GetTickCount64();
    int dispatched=0;
    do {
        auto left=GetTickCount64()-start;
        if(left>=3000) break;
        MsgWaitForMultipleObjectsEx(0,nullptr,DWORD(3000-left),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        MSG m{};
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) { ++dispatched;TranslateMessage(&m);DispatchMessageW(&m); }
    } while(GetTickCount64()-start<3000);
    UsageSample after;
    printf("Idle wait=%llu ms, messages=%d, process CPU=%.3f ms\n",GetTickCount64()-start,dispatched,(after.cpu-idle.cpu)/10000.0);
    expose(a);
    button(a,Images);
    SetWindowTextW(a.search,L"4K");
    pump(a,7000,[&]{return a.filtered.size()==1 && a.preview && a.preview->originalWidth==3840;});
    pump(a,240);
    {
        drag_tests::FakeLoop loop(a);
        drag_tests::observed.pixels=false;
        for (int i=0;i<12;++i) {
            drag_tests::drag(a.window,a.layout.view.left+60,a.layout.view.top+54);
            VERIFY(drag_tests::observed.ok && drag_tests::observed.path==a.selected()->path);
        }
        loop.verifyUnchanged();
    }
    dismiss(a);pump(a,350);
    UsageSample().print("Hidden after 12 file-only 4K drags");
    auto sender=CreateWindowW(L"STATIC",L"isolated 4K",0,0,0,2,2,HWND_MESSAGE,nullptr,nullptr,nullptr);
    VERIFY(sender);
    Clipboard input;
    {
        Outgoing image;
        image.dib=Pictures().file(L"build\\fixtures\\wide.png").dib();
        VERIFY(input.publish(sender,image));
    }
    pump(a,150);
    auto written=std::make_shared<std::atomic<bool>>(false);
    VERIFY(a.worker.submit(Job::Write,[written](History&){*written=true;}));
    pump(a,12000,[&]{return written->load();});
    pump(a,200);
    UsageSample().print("Hidden with 4K DIB on isolated clipboard");
    Outgoing next;
    next.text=L"完成 4K 截图测试";
    VERIFY(input.publish(sender,next));
    pump(a,300);
    UsageSample().print("Hidden after replacing 4K clipboard with text");
    expose(a);
    pump(a,9000,[&]{return a.listed && a.entries.size()>=2;});
    VERIFY(a.entries[0].text==next.text && a.entries[1].id>0 && a.entries[1].image);
    dismiss(a);
    DestroyWindow(sender);
}
int main(int argc,char** argv) {
    bool many=argc>1 && !strcmp(argv[1],"bench");
    try{
        if(argc>1 && !strcmp(argv[1],"hotkeys")) {
            probeShortcuts();
            printf("PASS %d hotkey assertions\n",checks);
            return 0;
        }
        isolate();
        ComApartment com;
        GdiSession gdi;
        const auto root=absolute(L"build\\ui-"+to_wstring(GetCurrentProcessId())+L"-"+to_wstring(now()));
        seed(root,many);
        App a;
        a.start(root,true,true);
        try {
            if(many) benchmark(a); else exercise(a,root);
        } catch(...){a.shutdown();throw;}
        a.shutdown();
        if(!many) emptyAndShortcuts();
        printf("PASS %d assertions\n",checks);
        return 0;
    } catch(const Failure& f){
        char msg[2048]{};
        WideCharToMultiByte(CP_UTF8,0,f.what.c_str(),-1,msg,2048,nullptr,nullptr);
        fprintf(stderr,"Application error: %s (last error %lu)\n",msg,GetLastError());
    } catch(const std::exception& e){ fprintf(stderr,"%s\n",e.what()); }
    return 1;
}
