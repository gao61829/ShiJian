#pragma once
namespace sj {
inline void App::initControls() {
    auto create=[&](const wchar_t* cls,const wchar_t* name,DWORD style,int id) {
        HWND result=CreateWindowExW(0,cls,name,WS_CHILD|WS_TABSTOP|style,0,0,10,10,
                        window,HMENU(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
        require(result!=nullptr,L"无法创建窗口控件");
        SetWindowSubclass(result,child,id,reinterpret_cast<DWORD_PTR>(this));
        return result;
    };
    search=create(L"EDIT",L"",ES_LEFT|ES_AUTOHSCROLL|WS_VISIBLE,Search);
    SendMessageW(search,EM_SETLIMITTEXT,300,0);
    SendMessageW(search,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"搜索"));
    WNDCLASSW board{};
    board.hInstance=GetModuleHandleW(nullptr);
    board.lpszClassName=L"ShiJian.Local.ClipboardStream.v1";
    board.lpfnWndProc=DefWindowProcW;
    board.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    board.style=CS_DBLCLKS|CS_HREDRAW|CS_VREDRAW;
    require(RegisterClassW(&board) || GetLastError()==ERROR_CLASS_ALREADY_EXISTS,L"无法创建剪贴板视图");
    feed=create(board.lpszClassName,L"剪贴板",0,Feed);
    GESTURECONFIG panConfig{GID_PAN,GC_PAN|GC_PAN_WITH_SINGLE_FINGER_VERTICALLY|GC_PAN_WITH_INERTIA,
                            GC_PAN_WITH_SINGLE_FINGER_HORIZONTALLY};
    SetGestureConfig(feed,0,1,&panConfig,sizeof(panConfig));
    list=create(L"LISTBOX",L"历史记录",LBS_NOTIFY|LBS_OWNERDRAWFIXED|LBS_NOINTEGRALHEIGHT|
                LBS_HASSTRINGS|LBS_WANTKEYBOARDINPUT|WS_VSCROLL,List);
    body=create(L"EDIT",L"",ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL|ES_NOHIDESEL,Body);
    SendMessageW(body,EM_SETLIMITTEXT,TextLimit+10,0);
    tip=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,
            CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,window,nullptr,GetModuleHandleW(nullptr),nullptr);
    auto button=[&](int id,const wchar_t* name,const wchar_t* hint=nullptr) {
        buttons[id]=create(L"BUTTON",name,BS_OWNERDRAW,id);
        if (tip && hint) {
            TOOLINFOW ti{};
            ti.cbSize=sizeof(ti);ti.uFlags=TTF_SUBCLASS|TTF_IDISHWND;
            ti.hwnd=window;ti.uId=UINT_PTR(buttons[id]);ti.lpszText=const_cast<wchar_t*>(hint);
            SendMessageW(tip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&ti));
        }
    };
    button(ClearQuery,L"清空搜索",L"清空搜索  Esc");
    button(Record,L"暂停记录",L"暂停或继续记录剪贴板");
    button(OpenFolder,L"打开截图文件夹",L"打开截图文件夹");
    button(Options,L"设置",L"设置和帮助");
    button(All,L"全部");button(Images,L"图片");button(Texts,L"文字");button(Favorites,L"收藏");
    button(Star,L"收藏",L"收藏或取消收藏  Ctrl + D");
    button(More,L"更多操作",L"更多操作");
    button(Primary,L"复制",L"复制并保留窗口，按回车复制并收起");
    button(Secondary,L"在文件夹中显示",L"定位原文件或另存为 PNG");
    button(Expand,L"放大预览",L"放大预览");
    button(Back,L"返回列表",L"返回列表  Esc");
}
inline void App::scale(int dpi) {
    fonts.reset(dpi);
    if(!search) return;
    SendMessageW(search,WM_SETFONT,WPARAM(fonts.normal),TRUE);
    SendMessageW(list,WM_SETFONT,WPARAM(fonts.normal),TRUE);
    SendMessageW(list,LB_SETITEMHEIGHT,0,px(81));
    stream.measuredWidth=0;
    SendMessageW(body,WM_SETFONT,WPARAM(fonts.text),TRUE);
    SendMessageW(body,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,0);
    for(int id=ClearQuery;id<ButtonEnd;++id)
        SendMessageW(buttons[id],WM_SETFONT,WPARAM(fonts.normal),TRUE);
    cache.clear();
    ++thumbToken; lastTop=-1;
    worker.cancelViews(false); requested.clear();
    position();
    if(visible) {delay(ThumbDelay,40);delay(ResizeDelay,120);}
}
inline void putWindow(HWND hwnd,RECT r,bool shown) {
    if(!hwnd) return;
    // Offscreen controls must receive their final bounds before the first asynchronous result.
    SetWindowPos(hwnd,nullptr,r.left,r.top,std::max(width(r),1),std::max(height(r),1),
                 SWP_NOACTIVATE|SWP_NOZORDER|(shown?SWP_SHOWWINDOW:SWP_HIDEWINDOW));
}
inline void App::position() {
    if(!search)return;
    auto area=client();
    if(width(area)<1 || height(area)<1)return;
    auto& a=layout;
    a.w=width(area);a.h=height(area);
    bool narrow=a.w<px(640);
    a.top=expanding?0:navHeight();a.bar=a.h;
    a.split=tab==1 && !expanding && !filtered.empty()?
        (narrow?px(106):bound(int(a.w*.353),px(236),px(366))):0;
    a.pad=a.w<px(540)?px(14):px(20);
    a.left=a.split+int(a.split>0);a.listTop=a.top;a.row=px(81);
    const int searchW=std::min(px(360),a.w-px(455));
    a.search=narrow?rect(px(15),px(55),a.w-px(30),px(37)):
                    rect(a.w-px(186)-searchW,px(13),searchW,px(38));
    int heading=reading()?px(57):px(68);
    a.header=rect(a.left,a.top,a.w-a.left,heading);
    a.view=rect(a.left+a.pad,a.header.bottom,a.w-a.left-2*a.pad,
                std::max(px(42),a.h-int(a.header.bottom)-px(68)));
    a.action=rect(a.left,a.view.bottom,a.w-a.left,px(68));
    a.foot=rect(0,a.h-px(126),a.w,px(126));
    putWindow(search,rect(a.search.left+px(35),a.search.top+(height(a.search)-px(20))/2,
             width(a.search)-px(70),px(21)),!expanding);
    measureStream();
    putWindow(feed,rect(0,a.top,a.w,a.h-a.top),onBoard() && !filtered.empty());
    putWindow(list,rect(0,a.listTop,a.split,a.bar-a.listTop),a.split>0);
    putWindow(body,inset(a.view,px(10),px(6)),reading());
    layoutButtons();
    redraw();
}
inline void App::layoutButtons() {
    if(!search || layout.w<1) return;
    const auto& a=layout;
    auto place=[&](int id,RECT r,bool shown=true){putWindow(buttons[id],r,shown);};
    bool narrow=a.w<px(640);
    int cy=narrow?px(25):px(32);
    place(ClearQuery,rect(a.search.right-px(34),a.search.top+(height(a.search)-px(30))/2,px(30),px(30)),
          !expanding && GetWindowTextLengthW(search)>0);
    place(Record,rect(a.w-px(172),cy-px(17),px(82),px(34)),!expanding);
    place(OpenFolder,rect(a.w-px(87),cy-px(18),px(36),px(36)),!expanding);
    place(Options,rect(a.w-px(47),cy-px(18),px(36),px(36)),!expanding);
    const int step=std::min(px(62),(a.w-px(191))/4);
    for(int i=0;i<4;++i)
        place(All+i,rect(px(11)+step*i,0,step,2*cy-1),!expanding);
    const auto* e=selected();
    bool details=e && !onBoard();
    bool image=details && e->image;
    const int y=a.header.top+(height(a.header)-px(36))/2,sy=a.action.top+px(14);
    place(Back,rect(a.left+px(11),y,px(36),px(36)),expanding);
    place(Star,rect(a.w-a.pad-px(75),y,px(35),px(36)),details);
    place(More,rect(a.w-a.pad-px(35),y,px(35),px(36)),details);
    place(Primary,rect(a.w-a.pad-px(118),sy,px(118),px(39)),details && !e->damaged);
    place(Secondary,rect(a.left+a.pad,sy,width(a.view)<px(315)?px(39):px(136),px(39)),image);
    place(Expand,rect(a.w-a.pad-px(166),sy,px(39),px(39)),image && !expanding);
}
inline void App::updateActions() {
    if(!search) return;
    const auto* e=selected();
    auto name=[&](int id,const wchar_t* value){
        if (windowText(buttons[id])!=value) SetWindowTextW(buttons[id],value);
        invalidate(id);
    };
    name(Star,e && e->star?L"取消收藏":L"收藏");
    name(Record,opts.paused?L"继续记录":L"暂停记录");
    name(Primary,copying?L"复制中…":!imageError.empty()?L"重新读取":e && e->image?L"复制图片":L"复制文字");
    name(Secondary,e && !e->path.empty()?L"在文件夹中显示":L"另存为 PNG");
    EnableWindow(buttons[Primary],!copying);
    EnableWindow(buttons[Expand],preview!=nullptr);
    EnableWindow(buttons[Record],ready && listening);
    layoutButtons();
}
inline void App::draw(HDC dc) {
    const auto& a=layout;
    fill(dc,client(),ink::paper);
    if(!expanding) {
        bool focus=GetFocus()==search;
        rounded(dc,a.search,px(10),ink::field,focus?RGB(161,206,197):CLR_INVALID);
        label(dc,rect(a.search.left+px(3),a.search.top,px(32),height(a.search)),glyph::search,
              fonts.symbol,focus?ink::accent:ink::muted,DT_CENTER);
        fill(dc,rect(0,a.top-1,a.w,1),ink::rule);
        if(a.split)fill(dc,rect(a.split,a.top,1,a.h-a.top),ink::rule);
    }
    if(!onBoard() || !selected()) {
        drawPreview(dc);
        drawStatus(dc);
    }
}
inline void App::drawPreview(HDC dc) {
    const auto& a=layout;
    const auto* e=selected();
    if(!e) {
        auto pane=rect(a.left,a.top,a.w-a.left,a.bar-a.top);
        int mid=pane.top+height(pane)/2;
        auto r=middle(pane,px(60),px(60));
        OffsetRect(&r,0,-px(37));
        rounded(dc,r,px(16),ink::mint);
        label(dc,r,failed?glyph::alert:!query.empty()?glyph::search:tab==3?glyph::star:glyph::history,
              fonts.big,ink::accent,DT_CENTER);
        wstring title,desc;
        if(failed) { title=L"无法打开历史记录"; desc=L"请检查本地数据目录和磁盘空间"; }
        else if(!listed){ title=L"正在整理记录…"; }
        else if(!query.empty()){title=L"没有找到相关内容";desc=L"换个关键词，或按 Esc 清空搜索"; }
        else if(tab==3){title=L"把常用内容留在这里";desc=L"选中记录，点击星标或按 Ctrl + D 收藏"; }
        else if(opts.paused){title=L"剪贴板记录已暂停";desc=L"点击右上角的「已暂停」即可继续"; }
        else if(tab==1 && folderMissing){ title=L"还没找到截图文件夹";desc=L"请在设置中选择截图保存位置"; }
        else if((tab==1 && !opts.image) || (tab==2 && !opts.text) || (!opts.image && !opts.text)){
            title=L"此类记录已关闭";desc=L"可在设置中开启相应的剪贴板记录";
        }
        else { title=tab==2?L"复制一段文字试试":L"截图和文字会出现在这里";
            desc=tab==2?L"复制后，可在这里搜索并再次使用":L"按 Win + Shift + S 截图，或按 Ctrl + C 复制"; }
        label(dc,rect(a.left+px(8),mid+px(8),width(pane)-px(16),px(29)),title,fonts.title,ink::dark,DT_CENTER);
        label(dc,rect(a.left+px(8),mid+px(41),width(pane)-px(16),px(24)),desc,fonts.normal,ink::muted,DT_CENTER);
        return;
    }
    const int start=a.left+(expanding?px(55):a.pad);
    const int titleW=a.w-a.pad-px(80)-start;
    if(reading()) {
        label(dc,rect(start,0,titleW,height(a.header)),formatTime(e->stamp),fonts.normal,ink::muted);
        return;
    }
    label(dc,rect(start,a.top+px(10),titleW,px(25)),e->title(),fonts.title,ink::dark);
    wstring meta=clockLabel(e->stamp);
    if(preview) meta+=L"   ·   "+to_wstring(preview->originalWidth)+L" × "+to_wstring(preview->originalHeight);
    meta+=L"   ·   "+formatSize(e->size);
    label(dc,rect(start,a.top+px(35),a.w-a.pad-start,px(22)),meta,fonts.small,ink::muted);
    const auto r=a.view;
    rounded(dc,r,px(9),ink::canvas);
    if(!imageError.empty()) {
        auto box=inset(r,px(10),px(5));
        auto old=SelectObject(dc,fonts.normal);
        SetTextColor(dc,ink::red);SetBkMode(dc,TRANSPARENT);
        auto measure=box;
        DrawTextW(dc,imageError.c_str(),-1,&measure,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
        box.top+=std::max(0,(height(box)-height(measure))/2);
        DrawTextW(dc,imageError.c_str(),-1,&box,DT_CENTER|DT_WORDBREAK|DT_NOPREFIX);
        SelectObject(dc,old);
    } else if(!preview) label(dc,r,L"正在读取图片…",fonts.normal,ink::muted,DT_CENTER);
    else {
        auto dst=imageBox();
        auto clip=inset(r,px(2),px(2));
        int saved=SaveDC(dc);
        IntersectClipRect(dc,clip.left,clip.top,clip.right,clip.bottom);
        blit(dc,dst,*preview);
        RestoreDC(dc,saved);
    }
}
inline void App::drawNotice(HDC dc,RECT area) {
    if(notice.empty() || width(area)<=px(60))return;
    int w=std::min(width(area)-px(22),measure(dc,notice,fonts.normal)+px(32));
    RECT box=rect(area.left+(width(area)-w)/2,area.bottom-px(50),w,px(35));
    rounded(dc,box,px(10),noticeColor==ink::red?RGB(135,45,45):RGB(36,60,61));
    label(dc,inset(box,px(10),0),notice,fonts.normal,ink::paper,DT_CENTER);
}
inline void App::drawStatus(HDC dc) {
    auto& a=layout;
    if(!notice.empty()) {
        if(reading()) drawNotice(dc,rect(a.left,a.action.top,a.w-a.left-px(154),height(a.action)-px(2)));
        else drawNotice(dc,a.view);
    } else if(expanding && preview) {
        auto pct=to_wstring(std::lround(double(width(imageBox()))*100/preview->originalWidth))+L"%";
        label(dc,rect((a.w-px(74))/2,a.action.top,px(74),px(68)),pct,fonts.small,ink::soft,DT_CENTER);
    }
}
inline void App::drawButton(const DRAWITEMSTRUCT& item) {
    PaintBuffer b(item.hDC,item.rcItem);
    paintControl(item.CtlID,b.dc,item.rcItem,item.itemState);
}
inline void App::paintControl(int id,HDC dc,RECT r,UINT flags) {
    bool pressed=(flags&ODS_SELECTED)!=0, hovered=hotButton==id || pressed;
    bool enabled=!(flags&ODS_DISABLED);
    auto normal=enabled?(hovered?ink::accent:ink::muted):ink::dim;
    fill(dc,r,ink::paper);
    if(id>=All && id<=Favorites){
        bool active=id==All+tab;
        if(hovered && !active) rounded(dc,middle(r,width(r)-px(4),px(34)),px(8),ink::panel);
        label(dc,r,windowText(buttons[id]),active?fonts.bold:fonts.normal,active?ink::accent:normal,DT_CENTER);
        if(active) rounded(dc,rect((width(r)-px(26))/2,r.bottom-px(6),px(26),px(3)),px(1),ink::accent);
    } else if(id==Record) {
        const bool running=ready && listening && !opts.paused && (opts.image||opts.text);
        if(hovered) rounded(dc,r,px(7),ink::hover);
        auto c=running?ink::accent:ink::amber;
        if(hovered) label(dc,rect(px(4),0,px(21),height(r)),running?glyph::pause:glyph::play,fonts.mini,c,DT_CENTER);
        else dot(dc,rect(px(10),(height(r)-px(7))/2,px(7),px(7)),c);
        wstring s=failed?L"不可用":!ready?L"准备中":!listening?L"监听失败":running?L"记录中":L"已暂停";
        if(hovered && ready && listening) s=running?L"暂停":L"继续";
        label(dc,rect(px(26),0,width(r)-px(26),height(r)),s,fonts.normal,running&&!hovered?ink::muted:c);
    } else if(id==Primary || id==Secondary) {
        auto e=selected();
        const bool main=id==Primary;
        auto bg=main?(enabled?(pressed?ink::strong:hovered?RGB(0,99,83):ink::accent):ink::dim):(hovered?ink::hover:ink::paper);
        auto fg=main?ink::paper:ink::dark;
        if(main || hovered)rounded(dc,r,px(9),bg);
        auto s=windowText(buttons[id]);
        auto icon=main?(imageError.empty()?glyph::copy:L"\uE72C"):e && !e->path.empty()?glyph::folder:glyph::save;
        if(!main && width(r)<px(60)) {
            if(icon==glyph::folder)folderGlyph(dc,r,px(21),normal);
            else label(dc,r,icon,fonts.symbol,normal,DT_CENTER);
            if(flags&ODS_FOCUS){auto box=inset(r,px(2),px(2));DrawFocusRect(dc,&box);}
            return;
        }
        HFONT f=main?fonts.bold:fonts.normal;
        int length=measure(dc,s,f);
        int x=std::max(px(4),(width(r)-length-px(25))/2);
        if(icon==glyph::folder) folderGlyph(dc,rect(x,0,px(19),height(r)),px(19),fg);
        else label(dc,rect(x,0,px(19),height(r)),icon,fonts.symbol,fg,DT_CENTER);
        label(dc,rect(x+px(25),0,width(r)-x-px(25),height(r)),s,f,fg);
    } else {
        auto sym=glyph::more;
        switch(id) {
            case Back:sym=glyph::back;break;
            case ClearQuery:sym=glyph::clear;break;
            case Options:sym=glyph::settings;break;
            case OpenFolder:sym=glyph::folder;break;
            case Star:if(selected() && selected()->star){sym=glyph::starOn;normal=ink::accent;} else sym=glyph::star;break;
            case Expand:sym=glyph::expand; break;
        }
        if(id==ClearQuery)fill(dc,r,ink::field);
        if(hovered) rounded(dc,r,px(7),ink::hover);
        if(id==OpenFolder) folderGlyph(dc,r,px(21),normal);
        else label(dc,r,sym,id==ClearQuery?fonts.mini:fonts.symbol,normal,DT_CENTER);
    }
    if((flags&ODS_FOCUS) && !(flags&ODS_NOFOCUSRECT)) {
        auto box=inset(r,px(3),px(3));DrawFocusRect(dc,&box);
    }
}
inline void App::drawRow(const DRAWITEMSTRUCT& item) {
    if(changing || item.itemID>=filtered.size()) return;
    PaintBuffer buffer(item.hDC,item.rcItem);
    HDC dc=buffer.dc;
    const auto& e=entries[filtered[item.itemID]];
    const RECT row=item.rcItem;
    fill(dc,row,ink::paper);
    const bool chosen=(item.itemState&ODS_SELECTED)!=0;
    bool hover=hoverRow==int(item.itemID);
    bool narrow=layout.w<px(640);
    RECT cell=inset(row,px(narrow?5:10),px(3));
    if(chosen || hover) rounded(dc,cell,px(9),chosen?ink::mint:ink::panel);
    int tw=narrow?std::max(px(40),width(cell)-px(10)):px(85);
    RECT thumb=rect(cell.left+px(narrow?5:9),row.top+(height(row)-px(56))/2,tw,px(56));
    drawThumb(dc,thumb,e);
    if(!narrow) {
        int left=thumb.right+px(12), right=cell.right-px(10), top=row.top+px(15);
        label(dc,rect(left,top,right-left-(e.star?px(21):0),px(24)),e.title(),
              chosen?fonts.bold:fonts.normal,ink::dark);
        if(e.star) label(dc,rect(right-px(16),top,px(17),px(24)),glyph::starOn,fonts.mini,ink::accent,DT_CENTER);
        label(dc,rect(left,top+px(27),right-left,px(21)),clockLabel(e.stamp),fonts.key,ink::muted);
    }
    if((item.itemState&ODS_FOCUS) && !(item.itemState&ODS_NOFOCUSRECT)){
        RECT box=inset(cell,px(3),px(3));DrawFocusRect(dc,&box);
    }
}
inline void App::expanded(bool on) {
    auto e=selected();
    if(on && (!e || e->damaged))return;
    resetPress();resetStreamPress();streamHover({});dismissStatus();
    expanding=on;zoomed=false;zoom=1;pan={};dragging=false;
    if(!reading() && GetWindowTextLengthW(body))SetWindowTextW(body,L"");
    if(onBoard()){++previewToken;preview.reset();imageError.clear();}
    position();
    if(on) {
        if(reading())populateText();
        ++thumbToken;worker.cancelViews(false);requested.clear();
        SetFocus(reading()?body:window);
    } else {
        SetFocus(onBoard()?feed:search);
        delay(ThumbDelay,10);
    }
    requestPreview();
    updateActions();
}
inline RECT App::imageBox() {
    if(!preview) return {};
    auto r=inset(layout.view,px(12),px(12));
    SIZE size=fitSize(preview->originalWidth,preview->originalHeight,std::max(1,width(r)),std::max(1,height(r)));
    if(expanding && zoomed) {
        size.cx=std::max(1L,std::lround(preview->originalWidth*zoom));
        size.cy=std::max(1L,std::lround(preview->originalHeight*zoom));
    }
    auto dst=middle(r,size.cx,size.cy);
    int x=std::max(0,(int(size.cx)-width(r))/2), y=std::max(0,(int(size.cy)-height(r))/2);
    pan.x=bound(pan.x,-x,x);pan.y=bound(pan.y,-y,y);
    OffsetRect(&dst,pan.x,pan.y);
    return dst;
}
inline void App::zoomBy(double factor) {
    if(!expanding || !preview) return;
    const auto dst=imageBox();
    double initial=width(dst)/double(preview->originalWidth);
    double maximum=std::min(8.0,64000.0/std::max(preview->originalWidth,preview->originalHeight));
    zoom=std::max(0.015,std::min(maximum,initial*factor));
    zoomed=true;
    pan.x=std::lround(pan.x*zoom/initial);pan.y=std::lround(pan.y*zoom/initial);
    delay(ResizeDelay,115);
    redraw(layout.view); redraw(layout.foot);
}
} // namespace sj
