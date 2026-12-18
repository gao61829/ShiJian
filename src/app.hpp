#pragma once
#include "clipboard.hpp"
#include "worker.hpp"
#include "paint.hpp"
#include "drag.hpp"
#include <optional>
#include <imm.h>

namespace sj {
constexpr UINT WM_TRAY=WM_APP+42, WM_REOPEN=WM_APP+43;
constexpr int HotkeyId=710;
enum Timer : UINT_PTR { ReadRetry=1, WriteRetry, FilterDelay, FolderDelay, PreviewDelay, ThumbDelay,
                         MessageExpiry, ResizeDelay, RetryTray, CleanDragFiles, CopyFeedback };
enum Action : int {
    Search=101, List, Body, Feed,
    ClearQuery, Record, OpenFolder, Options, All, Images, Texts, Favorites,
    Star, More, Primary, Secondary, Expand, Back, ButtonEnd,
    ShowPanel=301, ToggleText, ToggleImages, EnableFolder, ChooseFolder, ResetFolder,
    RestoreFiles, ClearHistory, RemoveItem, SaveAs, Locate, CopyPath, CopyFileItem, Refresh, AutoStart, Usage, Quit,
    HotkeyFirst=401, CountFirst=411
};
constexpr int limits[]={50,200,500};
constexpr const wchar_t* hotkeyNames[]={L"Ctrl + Alt + V",L"Ctrl + Shift + 空格",L"Alt + V",L"不使用快捷键"};
struct Layout {
    int w=0,h=0,top=0,split=0,bar=0,pad=0,row=0,left=0,listTop=0;
    RECT search{},view{},header{},action{},foot{};
};
struct Tile {
    std::shared_ptr<Picture> pic;
    ULONGLONG used=0;
};
enum class Part { None, Content, Read, Copy, Remove, Favorite, Track, Thumb };
struct Hit {
    int index=-1;
    Part part=Part::None;
    bool operator==(const Hit& other) const {return index==other.index && part==other.part;}
};
struct Snippet {
    struct Line { int start=0,length=0; };
    std::array<Line,3> lines{};
    int count=0;
    bool more=false,prefix=false;
};
struct Stream {
    // Coordinates are in pixels. Only text rows need measured line spans.
    vector<int> offsets;
    std::map<int,Snippet> snippets;
    int y=0,w=0,h=0,measuredWidth=0,line=0,wheel=0;
    int origin=0,touchY=0;
    Hit hover,press;
    POINT down{};
    bool scrolling=false;
    wstring pressedKey,done;
    int maxY() const {return offsets.empty()?0:std::max(0,offsets.back()-h);}
    int at(int pos) const {
        if(offsets.size()<2 || pos<0 || pos>=offsets.back()) return -1;
        return int(std::upper_bound(offsets.begin(),offsets.end(),pos)-offsets.begin())-1;
    }
    int first() const {return std::max(0,at(y));}
    RECT row(int index) const {return {0,offsets[index]-y,w,offsets[index+1]-y};}
};
class App {
public:
    HWND window=nullptr, search=nullptr, list=nullptr, body=nullptr, feed=nullptr, tip=nullptr;
    Stream stream;
    wstring copyKey;
    bool onBoard() const { return tab!=1 && !expanding; }
    bool reading() const {return expanding && selected() && !selected()->image;}
    HWND buttons[ButtonEnd]{};
    OleSession ole;
    DragCache dragFiles;
    DropOperation performDrop=DoDragDrop;
    HWND pressedImage=nullptr;
    POINT pressPoint{};
    Entry heldImage;
    bool transferring=false;
    Worker worker;
    Clipboard clipboard;
    Settings opts;
    Fonts fonts;
    Layout layout;
    HICON smallIcon=nullptr,largeIcon=nullptr;
    HWND previous=nullptr;
    HANDLE watching=INVALID_HANDLE_VALUE;
    UINT taskbarRestart=RegisterWindowMessageW(L"TaskbarCreated");
    bool test=false,visible=false,ready=false,failed=false,exiting=false;
    bool listed=false,loading=false,copying=false,hasTray=false,hotkey=false,listening=false;
    bool expanding=false,changing=false,zoomed=false,dragging=false;
    bool folderMissing=false,tooMany=false;
    int tab=0,current=-1,hoverRow=-1,hotButton=0,lastTop=-1;
    int tries=0,writeTries=0,menuDepth=0;
    double zoom=1.0;
    POINT pan{},dragAt{},panAt{};
    std::atomic<unsigned> rosterToken{0};
    unsigned previewToken=0,thumbToken=0;
    wstring query,notice,imageError,folderPath;
    COLORREF noticeColor=ink::accent;
    vector<Entry> entries;
    vector<size_t> filtered;
    std::map<wstring,Tile> cache;
    std::set<wstring> requested;
    std::shared_ptr<Picture> preview;
    std::shared_ptr<Outgoing> outgoing;
    size_t folderCount=0;
    HWND control(int id) const {
        if(id==Search) return search;
        if(id==List) return list;
        if(id==Body) return body;
        if(id==Feed) return feed;
        return id>=ClearQuery && id<ButtonEnd ? buttons[id] : nullptr;
    }
    int px(int i)const { return fonts.px(i); }
    int navHeight()const {return layout.w<px(640)?px(106):px(64);}
    const Entry* selected() const {
        return current>=0 && current<int(filtered.size()) ? &entries[filtered[current]] : nullptr;
    }
    RECT client() const { RECT r{};GetClientRect(window,&r);return r; }
    void redraw(RECT rc) { if(window) InvalidateRect(window,&rc,FALSE); }
    void redraw() { if(window) InvalidateRect(window,nullptr,FALSE); }
    void invalidate(int id){ if(control(id)) InvalidateRect(control(id),nullptr,FALSE); }
    void delay(UINT_PTR code, UINT ms) { SetTimer(window,code,ms,nullptr); }
    void cancel(UINT_PTR code) { KillTimer(window,code); }
    void status(wstring message,COLORREF color=ink::accent,int ms=2800);
    void dismissStatus();
    void error(wstring message){status(move(message),ink::red,5800);}
    void start(const wstring& path,bool quiet=false,bool testing=false);
    void initControls();
    void scale(int dpi);
    void position();
    void layoutButtons();
    void show(bool reset=true);
    void hide(bool restore=true);
    void shutdown();
    void installTray();
    void updateTray();
    void bindKey(bool notify);
    void setWatch();
    void stopWatching();
    void setOptions(Settings next);
    void onReady(const Settings& settings);
    void onError(Job kind,const wstring& why);
    void reload(bool first=false);
    void filter(bool first=false, const wstring& keep=L"",const wstring& anchor=L"");
    void switchTab(int next);
    void select(int index,bool force=false,bool reveal=true);
    void populateText();
    void measureStream(bool rebuild=false);
    void scrollStream(int y,bool follow=true);
    void revealRow(int row);
    void resetStreamPress();
    RECT streamTrack(bool thumb) const;
    RECT partBox(int row,Part part) const;
    Hit streamHit(POINT point) const;
    void streamHover(Hit hit);
    std::optional<LRESULT> streamEvent(UINT m,WPARAM w,LPARAM l);
    void drawStream(HDC dc);
    void drawThumb(HDC dc,RECT box,const Entry& e);
    void drawNotice(HDC dc,RECT area);
    void requestPreview();
    void requestThumbs();
    void releaseVisuals();
    void updateActions();
    void expanded(bool on);
    void cleanDragFiles();
    void armImage(HWND source,POINT point,const Entry& item);
    void resetPress();
    bool pointerEvent(HWND source,UINT message,WPARAM keys,LPARAM coords);
    void dragOut(Entry item);
    int imageRow(POINT point) const;
    void zoomBy(double factor);
    RECT imageBox();
    void readClipboard();
    void copy(bool hideWhenDone);
    void publish();
    void command(int action);
    void toggleStar();
    void removeItem();
    void exportImage();
    void fileLocation();
    void chooseFolder();
    void popup(int source,POINT pt);
    void help();
    void setStartup(bool on);
    bool startup() const;
    void draw(HDC dc);
    void drawPreview(HDC dc);
    void drawStatus(HDC dc);
    void drawButton(const DRAWITEMSTRUCT& d);
    void drawRow(const DRAWITEMSTRUCT& d);
    void paintControl(int id,HDC dc,RECT r,UINT flags);
    void onTimer(UINT_PTR timer);
    bool pretranslate(MSG& msg);
    int loop();
    LRESULT dispatch(UINT m,WPARAM w,LPARAM l);
    static LRESULT CALLBACK procedure(HWND hwnd,UINT m,WPARAM w,LPARAM l);
    static LRESULT CALLBACK child(HWND hwnd,UINT m,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR ref);
};
} // namespace sj
#include "library.inl"
#include "stream.inl"
#include "view.inl"
#include "drag.inl"
#include "actions.inl"
#include "window.inl"
