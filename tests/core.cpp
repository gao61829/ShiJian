#include "clipboard.hpp"
#include <psapi.h>
#include <cstdio>
#include <stdexcept>
using namespace sj;

static int checks=0;
#define VERIFY(cond) do { if(!(cond)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#cond); throw std::runtime_error("assertion failed"); } ++checks; } while(false)
static void sayError(const Failure& f) {
    char txt[1600]{};
    WideCharToMultiByte(CP_UTF8,0,f.what.c_str(),-1,txt,sizeof(txt),nullptr,nullptr);
    std::fprintf(stderr,"%s\n",txt);
}
static void mem(const char* label) {
    PROCESS_MEMORY_COUNTERS_EX m{};
    if(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m)))
        printf("%s: working set %.2f MiB; private commit %.2f MiB\n",label,double(m.WorkingSetSize)/MiB,double(m.PrivateUsage)/MiB);
}
static Picture sample(UINT w=151,UINT h=107) {
    Picture p;
    p.allocate(w,h);
    for (UINT y=0;y<h;++y) for (UINT x=0;x<w;++x) {
        BYTE* s=p.pixels.data()+4*(size_t(y)*w+x);
        s[0]=BYTE(x);s[1]=BYTE(y);s[2]=BYTE(y+x);s[3]=255;
    }
    return p;
}
static void images() {
    Pictures pictures;
    const auto p=sample();
    auto encoded=pictures.encode(p);
    VERIFY(pngSignature(encoded));
    auto full=pictures.png(encoded);
    VERIFY(full.width==151 && full.height==107 && full.pixels==p.pixels);
    auto small=pictures.png(encoded,64,64);
    VERIFY(small.width==64 && small.height==45 && small.originalWidth==151 && small.originalHeight==107);
    auto dib=p.dib();
    auto imported=Picture::fromDib(dib);
    VERIFY(imported.pixels==p.pixels);
    Bytes owned=dib;
    auto originalStorage=owned.data();
    auto taken=Picture::fromDib(move(owned));
    VERIFY(taken.pixels.data()==originalStorage && taken.pixels==p.pixels);
    BITMAPINFOHEADER hdr{};
    hdr.biSize=sizeof(hdr); hdr.biWidth=2;hdr.biHeight=-2;hdr.biPlanes=1;hdr.biBitCount=24;
    Bytes tiny(sizeof(hdr)+16);
    memcpy(tiny.data(),&hdr,sizeof(hdr));
    BYTE bottom[]={0,1,2,3,4,5,0,0,6,7,8,9,10,11,0,0};
    memcpy(tiny.data()+sizeof(hdr),bottom,16);
    auto rgb=Picture::fromDib(tiny);
    VERIFY(rgb.pixels==Bytes({0,1,2,255,3,4,5,255,6,7,8,255,9,10,11,255}));
    for(size_t len:{size_t(0),size_t(35),size_t(40),dib.size()-1}) {
        bool bad=false;
        try { Picture::fromDib(Bytes(dib.begin(),dib.begin()+len)); } catch (const Failure&) { bad=true; }
        VERIFY(bad);
    }
    bool excessive=false;
    try { Picture big; big.allocate(50000,50000); } catch (const Failure&) { excessive=true; }
    VERIFY(excessive);
    auto alpha=sample(2,2); alpha.pixels[3]=0;
    auto rgba=pictures.png(pictures.encode(alpha));
    VERIFY(rgba.pixels==alpha.pixels);
    rgba.flatten();
    VERIFY(rgba.pixels[0]==255 && rgba.pixels[3]==255);
}
static void record(History& h,const wstring& text,Int stamp,int limit=200) {
    Capture input{Format::Text,stamp,byteString(text)};
    h.add(input,limit);
}
static void historyTests(const wstring& root) {
    Settings opts;
    opts.customFolder=join(root,L"样本截图");
    Int stamp=now();
    const wstring content=L"中文\n保留  空格 \tclip-aBc Ω \U0001f340 ";
    const auto path=join(opts.customFolder,L"会议记录.PNG");
    {
        History h;
        h.open(root);
        VERIFY(CreateDirectoryW(opts.customFolder.c_str(),nullptr));
        h.configure(opts);
        record(h,content,stamp-Second);
        record(h,L"第二条",stamp);
        record(h,content,stamp+1);
        auto list=h.list(opts);
        VERIFY(list.entries.size()==2);
        const auto& first=list.entries.front();
        VERIFY(first.text==content);
        VERIFY(first.matches(0,L"中文") && first.matches(2,L"abc") && !first.matches(1,L"") && !first.matches(3,L""));
        h.star(first,true,200);
        h.clearRecent();
        VERIFY(h.list(opts).entries.size()==1);
        auto p=sample();
        auto png=h.pictures().encode(p);
        savePng(path,png);
        Capture screen{Format::Dib,now(),p.dib()};
        h.add(screen,200);
        Capture screenAgain{Format::Png,now(),png};
        h.add(screenAgain,200);
        list=h.list(opts);
        VERIFY(list.entries.size()==2 && list.fileCount==1);
        auto shot=list.entries.front();
        VERIFY(shot.image && shot.id>0 && shot.path==path && shot.matches(1,L"记录"));
        VERIFY(h.load(shot).pixels==p.pixels);
        auto out=copyImage(h,shot,false);
        VERIFY(Picture::fromDib(out.dib).pixels==p.pixels && !out.png.empty());
        {
            // Recopy outside the time window. A previous exact match survives reopening.
            History reopened;
            reopened.open(root);
            Capture repeated{Format::Png,now()+60*Second,png};
            reopened.add(repeated,200);
            auto linked=reopened.list(opts);
            VERIFY(linked.entries.size()==2 && linked.entries.front().path==path);
            savePng(path,reopened.pictures().encode(sample(137,120)));
            auto changed=reopened.list(opts);
            VERIFY(changed.entries.size()==3 && changed.entries.front().path.empty());
            savePng(path,png);
            Capture fresh{Format::Png,now(),png};
            reopened.add(fresh,200);
            auto restored=reopened.list(opts);
            VERIFY(restored.entries.size()==2 && restored.entries.front().path==path);
            shot=restored.entries.front();
        }
        savePng(join(opts.customFolder,L"另一张.png"),h.pictures().encode(sample(223,132)));
        VERIFY(h.list(opts).entries.size()==3);
        h.remove(shot);
        VERIFY(h.list(opts).entries.size()==2);
        VERIFY(h.pictures().file(path).pixels==p.pixels);
        h.restoreHidden();
        VERIFY(h.list(opts).entries.size()==3);
        for(auto& e:h.list(opts).entries) if (e.path==path) h.star(e,true,200);
        opts.paused=true; opts.hotkey=1; opts.limit=50;
        h.configure(opts);
    }
    {
        History h;
        h.open(root);
        auto read=h.settings();
        VERIFY(read.paused && read.hotkey==1 && read.limit==50 && read.customFolder==opts.customFolder);
        auto list=h.list(read);
        VERIFY(list.entries.size()==3);
        int stars=0;
        for (const auto& e:list.entries) { if(e.star) ++stars; if(!e.image) VERIFY(e.text==content); }
        VERIFY(stars==2);
        opts.folderEnabled=false;
        for (int i=0;i<56;++i) record(h,L"批次 "+to_wstring(i),stamp+100+i,50);
        list=h.list(opts);
        VERIFY(list.entries.size()==51 && list.entries.front().text==L"批次 55" && list.entries.back().star);
        h.clearRecent();
        VERIFY(h.list(opts).entries.size()==1);
        auto original=h.list(opts).entries.front();
        h.star(original,false,50);
        h.clearRecent();
        VERIFY(h.list(opts).entries.empty());
        Bytes tooLarge(TextLimit+2);
        Capture input{Format::Text,stamp,move(tooLarge)};
        bool rejected=false;
        try { h.add(input,200); } catch (const Failure&) { rejected=true; }
        VERIFY(rejected);
        auto arbitrary=byteString(content);
        auto sealed=protect(arbitrary);
        VERIFY(protect(sealed,false)==arbitrary && std::search(sealed.begin(),sealed.end(),arbitrary.begin(),arbitrary.end())==sealed.end());
        auto start=GetTickCount64();
        for (int i=0;i<200;++i) record(h,L"压力测试 sample "+to_wstring(i),stamp+i);
        auto loaded=GetTickCount64();
        list=h.list(opts);
        VERIFY(list.entries.size()==200 && list.entries.front().text==L"压力测试 sample 199");
        printf("200 commits %llu ms, 200-item list %llu ms\n",loaded-start,GetTickCount64()-loaded);
        h.clearRecent();
        wstring large(TextLimit/2,L'字');
        for (int i=0;i<18;++i) {
            large.front()=wchar_t(L'A'+i);
            record(h,large,stamp+i);
        }
        auto capped=h.list(opts);
        VERIFY(capped.entries.size()==16 && capped.entries.front().text==large);
        VERIFY(capped.entries.back().text.front()==L'C');
        h.clearRecent();
        h.release();
    }
}
// Private window station = private clipboard. Abort before any clipboard call if isolation fails.
static void clipboardTests() {
    HWINSTA station=CreateWindowStationW(nullptr,0,WINSTA_ALL_ACCESS,nullptr);
    VERIFY(station && SetProcessWindowStation(station));
    HDESK desktop=CreateDesktopW(L"IsolatedTests",nullptr,nullptr,0,GENERIC_ALL,nullptr);
    VERIFY(desktop && SetThreadDesktop(desktop));
    VERIFY(GetProcessWindowStation()==station);
    HWND a=CreateWindowW(L"STATIC",L"A",0,0,0,1,1,HWND_MESSAGE,nullptr,nullptr,nullptr);
    HWND b=CreateWindowW(L"STATIC",L"B",0,0,0,1,1,HWND_MESSAGE,nullptr,nullptr,nullptr);
    VERIFY(a && b);
    Clipboard sender,receiver;
    Settings opts;
    Capture data;
    Outgoing out;
    out.text=L"测试文本  \r\nUTF-16 \U0001f338";
    VERIFY(AddClipboardFormatListener(b));
    VERIFY(sender.publish(a,out));
    MSG msg{};
    DWORD before=GetTickCount();
    bool notified=false;
    do {
        if(PeekMessageW(&msg,b,WM_CLIPBOARDUPDATE,WM_CLIPBOARDUPDATE,PM_REMOVE)) { notified=true; break; }
        Sleep(1);
    } while (GetTickCount()-before<500);
    VERIFY(notified);
    VERIFY(receiver.read(b,opts,data)==Clipboard::Collected && wideString(data.data)==out.text);
    VERIFY(sender.read(a,opts,data)==Clipboard::Ignore && receiver.read(b,opts,data)==Clipboard::Ignore);
    out.text.clear();
    auto p=sample();
    out.dib=p.dib();
    VERIFY(sender.publish(a,out));
    VERIFY(receiver.read(b,opts,data)==Clipboard::Collected && data.format==Format::Dib && Picture::fromDib(data.data).pixels==p.pixels);
    ComApartment apt;
    Pictures pic;
    out.png=pic.encode(p);
    VERIFY(sender.publish(a,out));
    VERIFY(receiver.read(b,opts,data)==Clipboard::Collected && data.format==Format::Png && pic.png(data.data).pixels==p.pixels);
    for(auto flag:{L"CanIncludeInClipboardHistory",L"ExcludeClipboardContentFromMonitorProcessing",L"Clipboard Viewer Ignore"}) {
        {
            ClipLock lock(a);
            VERIFY(lock.acquired && EmptyClipboard());
            ClipBlock secret,marker;
            DWORD zero=0;
            secret.put(L"dummy",10,2); marker.put(&zero,4);
            VERIFY(secret.transfer(CF_UNICODETEXT) && marker.transfer(RegisterClipboardFormatW(flag)));
        }
        VERIFY(receiver.read(b,opts,data)==Clipboard::Ignore);
    }
    opts.paused=true;
    VERIFY(sender.publish(a,out));
    VERIFY(receiver.read(b,opts,data)==Clipboard::Ignore);
    VERIFY(RemoveClipboardFormatListener(b));
    DestroyWindow(a); DestroyWindow(b);
    printf("Isolated window station: clipboard + notification checks OK\n");
}
int main(int argc,char** argv) {
    try {
        if (argc>1 && !strcmp(argv[1],"clipboard")) {
            clipboardTests();
        } else {
            ComApartment apt;
            Roster directory;
            auto t=GetTickCount64();
            scanFolder(screenshotFolder(),directory);
            printf("Read-only system folder: %zu files in %llu ms, unavailable=%d\n",directory.fileCount,GetTickCount64()-t,directory.folderMissing);
            mem("Metadata only");
            images();
            historyTests(L"build\\test-"+to_wstring(GetCurrentProcessId())+L"-"+to_wstring(now()));
            mem("After synthetic history tests");
        }
        printf("PASS %d checks\n",checks);
        return 0;
    } catch(const Failure& f) { sayError(f); }
      catch(const std::exception& e) { fprintf(stderr,"%s\n",e.what()); }
    return 1;
}
