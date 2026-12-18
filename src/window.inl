#pragma once
namespace sj {
inline void App::start(const wstring& path,bool quiet,bool testing) {
    test=testing;
    dragFiles.init(path);
    check(ole.result,L"无法初始化 Windows 拖放服务");
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES|ICC_WIN95_CLASSES};
    InitCommonControlsEx(&controls);
    auto module=GetModuleHandleW(nullptr);
    largeIcon=static_cast<HICON>(LoadImageW(module,MAKEINTRESOURCEW(1),IMAGE_ICON,64,64,LR_SHARED));
    smallIcon=static_cast<HICON>(LoadImageW(module,MAKEINTRESOURCEW(1),IMAGE_ICON,GetSystemMetrics(SM_CXSMICON),
                                                GetSystemMetrics(SM_CYSMICON),LR_SHARED));
    WNDCLASSEXW wc{};
    wc.cbSize=sizeof(wc);wc.hInstance=module;wc.lpszClassName=WindowClass;wc.lpfnWndProc=procedure;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=largeIcon;wc.hIconSm=smallIcon;
    wc.style=CS_DBLCLKS;
    require(RegisterClassExW(&wc) || GetLastError()==ERROR_CLASS_ALREADY_EXISTS,L"无法注册主窗口");
    RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    const int dpi=int(dpiFor(nullptr));
    fonts.reset(dpi);
    int w=std::min(width(work),px(902)),h=std::min(height(work),px(625));
    RECT place=middle(work,w,h);
    const auto hwnd=CreateWindowExW(0,WindowClass,L"拾剪",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        place.left,place.top,w,h,nullptr,nullptr,module,this);
    require(hwnd!=nullptr,L"无法创建主窗口");
    COLORREF background=ink::paper;
    DwmSetWindowAttribute(window,35,&background,sizeof(background)); // Windows 11 caption
    initControls();scale(dpiFor(window));
    cleanDragFiles();
    if(!test) installTray();
    worker.start(window,path,[this](Settings settings){onReady(settings);},
                 [this](Job kind,wstring why){onError(kind,why);});
    if(!quiet || (!hasTray && !test)) show();
}
inline void App::show(bool reset) {
    if(exiting) return;
    if (!test) {
        auto from=GetForegroundWindow();
        if(from && from!=window && !IsChild(window,from)) previous=from;
        if (!visible && previous && !IsZoomed(window)) {
            HMONITOR m=MonitorFromWindow(previous,MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{};mi.cbSize=sizeof(mi);
            if(m!=MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST) && GetMonitorInfoW(m,&mi)) {
                RECT r{};GetWindowRect(window,&r);
                auto center=middle(mi.rcWork,std::min(width(r),width(mi.rcWork)),std::min(height(r),height(mi.rcWork)));
                SetWindowPos(window,nullptr,center.left,center.top,width(center),height(center),SWP_NOZORDER|SWP_NOACTIVATE);
            }
        }
    }
    bool fresh=!visible;
    visible=true;
    if(fresh) {
        if(!notice.empty())delay(MessageExpiry,4200);
        position();
        updateActions();
        if(ready) {
            setWatch();
            reload(reset);
        }
    }
    if(!test) {
        ShowWindow(window,IsIconic(window)?SW_RESTORE:SW_SHOW);
        if(!(GetWindowLongW(window,GWL_STYLE)&WS_VISIBLE)) ShowWindow(window,SW_SHOW);
        SetForegroundWindow(window);
        SetFocus(search);
        SendMessageW(search,EM_SETSEL,0,-1);
        UpdateWindow(window);
    }
}
inline void App::hide(bool restore) {
    if(!visible) return;
    resetPress();
    if(!test && !hasTray && !hotkey) {
        ShowWindow(window,SW_MINIMIZE);return;
    }
    if(!test) ShowWindow(window,SW_HIDE);
    visible=false;
    stopWatching();
    releaseVisuals();
    if(restore && !test && previous && IsWindow(previous) && !IsIconic(previous)) SetForegroundWindow(previous);
    previous=nullptr;
}
inline void App::shutdown() {
    if(exiting) return;
    exiting=true;
    resetPress();
    resetStreamPress();
    cancel(CleanDragFiles);
    dragFiles.sweep(now(),true);
    if(listening) RemoveClipboardFormatListener(window);
    if(hotkey) UnregisterHotKey(window,HotkeyId);
    if(hasTray) {auto n=trayInfo(window);Shell_NotifyIconW(NIM_DELETE,&n);hasTray=false;}
    stopWatching();
    ++rosterToken;++previewToken;++thumbToken;
    worker.stop();
    if(tip && IsWindow(tip)) DestroyWindow(tip);
    if(window && IsWindow(window)) DestroyWindow(window);
    window=nullptr;
}
inline void App::onTimer(UINT_PTR timer) {
    cancel(timer);
    switch(timer) {
        case ReadRetry:readClipboard();break;
        case WriteRetry:publish();break;
        case FilterDelay:if(visible) filter(true);break;
        case FolderDelay:reload();break;
        case ThumbDelay:requestThumbs();break;
        case PreviewDelay:case ResizeDelay:requestPreview();break;
        case MessageExpiry:dismissStatus();break;
        case CopyFeedback:stream.done.clear();invalidate(Feed);break;
        case RetryTray:if(!hasTray) installTray();break;
        case CleanDragFiles:cleanDragFiles();break;
    }
}
inline bool imeComposing(HWND hwnd) {
    HIMC im=ImmGetContext(hwnd);
    if(!im) return false;
    bool composing=ImmGetCompositionStringW(im,GCS_COMPSTR,nullptr,0)>0;
    ImmReleaseContext(hwnd,im);
    return composing;
}
inline bool App::pretranslate(MSG& m) {
    if(!visible || m.message!=WM_KEYDOWN || (m.hwnd!=window && !IsChild(window,m.hwnd))) return false;
    auto focus=m.hwnd;
    bool ctrl=(GetKeyState(VK_CONTROL)&0x8000)!=0, shift=(GetKeyState(VK_SHIFT)&0x8000)!=0;
    const int key=int(m.wParam);
    if (focus==search && (key==VK_RETURN || key==VK_ESCAPE || key==VK_UP || key==VK_DOWN) && imeComposing(search))
        return false;
    if(ctrl) {
        if(key=='F') {
            if(expanding) expanded(false);
            SetFocus(search); SendMessageW(search,EM_SETSEL,0,-1);return true;
        }
        if(key>='1' && key<='4'){switchTab(key-'1');return true;}
        if(key=='D'){if(!(m.lParam&(1<<30))) toggleStar();return true;}
        if(key=='A' && (focus==search || focus==body)){SendMessageW(focus,EM_SETSEL,0,-1);return true;}
        if(key=='C') {
            if(focus==search || focus==body) {
                DWORD start=0,end=0;
                SendMessageW(focus,EM_GETSEL,WPARAM(&start),LPARAM(&end));
                if(end>start) return false;
            }
            copy(false);return true;
        }
        if(key=='S' && selected() && selected()->image){exportImage();return true;}
    }
    if(key==VK_ESCAPE){
        if(pressedImage) resetPress();
        else if(stream.press.part!=Part::None)resetStreamPress();
        else if(expanding) expanded(false);
        else if(GetWindowTextLengthW(search)) command(ClearQuery);
        else hide();
        return true;
    }
    if(key==VK_F5){command(Refresh);return true;}
    if(key==VK_F1){help();return true;}
    if(key==VK_TAB) {
        HWND order[]={search,buttons[ClearQuery],buttons[Record],buttons[OpenFolder],buttons[Options],
            buttons[All],buttons[Images],buttons[Texts],buttons[Favorites],feed,list,buttons[Back],buttons[Star],
            buttons[More],body,buttons[Secondary],buttons[Expand],buttons[Primary]};
        int i=0,n=int(std::size(order));
        for(;i<n && order[i]!=focus;++i){}
        for(int j=0;j<n;++j) {
            i=(i+(shift?n-1:1))%n;
            if((GetWindowLongW(order[i],GWL_STYLE)&WS_VISIBLE) && IsWindowEnabled(order[i])) {SetFocus(order[i]);break;}
        }
        return true;
    }
    if(key==VK_RETURN) {
        if(m.lParam&(1<<30)) return true;
        if(focus!=window && GetDlgCtrlID(focus)>=ClearQuery && GetDlgCtrlID(focus)<ButtonEnd)
            SendMessageW(focus,BM_CLICK,0,0);
        else {
            if(windowText(search)!=query) filter(true);
            copy(true);
        }
        return true;
    }
    if(reading() && (key==VK_PRIOR || key==VK_NEXT || key==VK_UP || key==VK_DOWN)) return false;
    if(key==VK_SPACE && selected() && (focus==feed || focus==list ||
       (focus==search && !GetWindowTextLengthW(search) && !imeComposing(search)))) {
        if(!(m.lParam&(1<<30))) expanded(true);
        return true;
    }
    if(key==VK_DELETE && (focus==list || focus==feed || (focus==search && !GetWindowTextLengthW(search)))) {
        if(!(m.lParam&(1<<30))) removeItem();
        return true;
    }
    if(key==VK_UP || key==VK_DOWN || key==VK_PRIOR || key==VK_NEXT){
        if(windowText(search)!=query) filter(true);
        bool page=key==VK_PRIOR || key==VK_NEXT;
        int step=page?std::max(1,(layout.bar-layout.listTop)/std::max(1,layout.row)):1;
        int direction=(key==VK_UP || key==VK_PRIOR)?-1:1;
        int target=current+direction*step;
        if(page && onBoard() && current>=0) {
            int pos=stream.offsets[current]+direction*stream.h;
            target=stream.at(bound(pos,0,stream.offsets.back()-1));
        }
        if(expanding && tab!=1 && !filtered.empty() &&
           !entries[filtered[bound(target,0,int(filtered.size())-1)]].image)expanded(false);
        select(target);
        return true;
    }
    if((focus==list || focus==feed) && (key==VK_HOME || key==VK_END)){select(key==VK_HOME?0:int(filtered.size())-1);return true;}
    if(expanding) {
        if(key==VK_OEM_PLUS || key==VK_ADD){zoomBy(1.2);return true;}
        if(key==VK_OEM_MINUS || key==VK_SUBTRACT){zoomBy(1/1.2);return true;}
        if(key=='0'){zoomed=false;pan={};requestPreview();redraw();return true;}
    } else if(!ctrl && focus!=search && focus!=body && ((key>='0' && key<='Z') || key==VK_BACK)) {
        SetFocus(search);m.hwnd=search;
    }
    return false;
}
inline int App::loop() {
    MSG m{};
    for (;;) {
        DWORD n=watching==INVALID_HANDLE_VALUE?0:1;
        auto result=MsgWaitForMultipleObjectsEx(n,n?&watching:nullptr,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if(result==WAIT_FAILED) {
            if(n){stopWatching();continue;}
            shutdown();return 1;
        }
        if(n && result==WAIT_OBJECT_0) {
            if(!FindNextChangeNotification(watching)) stopWatching();
            delay(FolderDelay,330);
        }
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {
            if(m.message==WM_QUIT) return int(m.wParam);
            try {
                if (pretranslate(m)) continue;
                TranslateMessage(&m);DispatchMessageW(&m);
            } catch (const Failure& f) {error(f.what);}
              catch (...) {error(L"操作失败，请稍后重试");}
        }
    }
}
inline LRESULT CALLBACK App::child(HWND hwnd,UINT m,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR ref) {
    App& app=*reinterpret_cast<App*>(ref);
    if(id==Feed) {
        try { if(auto result=app.streamEvent(m,w,l))return *result; }
        catch(const Failure& f){app.resetStreamPress();app.error(f.what);return 0;}
        catch(...){app.resetStreamPress();app.error(L"暂时无法操作，请重试");return 0;}
    }
    if(id==List) {
        try {
            if(app.pointerEvent(hwnd,m,w,l)) return 0;
            if(m==WM_LBUTTONDOWN || m==WM_LBUTTONDBLCLK) {
                POINT pt{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
                int index=app.imageRow(pt);
                if(index>=0) {
                    SetFocus(hwnd);
                    app.select(index);
                    if(m==WM_LBUTTONDBLCLK) app.copy(true);
                    else if(app.selected()) app.armImage(hwnd,pt,*app.selected());
                    return 0;
                }
            }
        } catch(const Failure& f){ app.resetPress(); app.error(f.what);return 0; }
          catch(...){ app.resetPress(); app.error(L"图片拖出失败，请重试");return 0; }
    }
    if(m==WM_NCDESTROY) RemoveWindowSubclass(hwnd,child,id);
    if(m==WM_KEYDOWN && w==VK_ESCAPE && id==Search) return 0;
    if((m==WM_SETFOCUS || m==WM_KILLFOCUS) && id==Search) app.redraw(app.layout.search);
    if(m==WM_MOUSEMOVE && (id==List || id>=ClearQuery)) {
        TRACKMOUSEEVENT event{sizeof(event),TME_LEAVE,hwnd,0};
        TrackMouseEvent(&event);
        if(id==List) {
            DWORD hit=DWORD(SendMessageW(hwnd,LB_ITEMFROMPOINT,0,l));
            int index=HIWORD(hit)?-1:int(LOWORD(hit));
            if(index!=app.hoverRow){app.hoverRow=index;app.invalidate(List);}
        } else if(int(id)!=app.hotButton) {
            app.hotButton=int(id); app.invalidate(int(id));
        }
    }
    if(m==WM_MOUSELEAVE) {
        if(id==List){ app.hoverRow=-1;app.invalidate(List); }
        else if(app.hotButton==int(id)){app.hotButton=0;app.invalidate(int(id));}
    }
    if(m==WM_SETCURSOR && id>=ClearQuery && IsWindowEnabled(hwnd)) {
        SetCursor(LoadCursorW(nullptr,IDC_HAND));return TRUE;
    }
    if(m==WM_MOUSEWHEEL && (id==Search || id>=ClearQuery))return SendMessageW(app.window,m,w,l);
    if(id==List && (m==WM_VSCROLL || m==WM_MOUSEWHEEL || m==WM_LBUTTONUP || m==WM_KEYUP)) {
        auto result=DefSubclassProc(hwnd,m,w,l);
        app.delay(ThumbDelay,24);
        return result;
    }
    if(id==List && m==WM_CONTEXTMENU) {
        POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        if(p.x==-1 && p.y==-1) { RECT r{};GetWindowRect(hwnd,&r);p={r.left+app.px(48),r.top+app.px(28)}; }
        else {
            auto pos=p;ScreenToClient(hwnd,&pos);
            auto hit=SendMessageW(hwnd,LB_ITEMFROMPOINT,0,MAKELPARAM(pos.x,pos.y));
            if(HIWORD(hit)) return 0;
            RECT row{};SendMessageW(hwnd,LB_GETITEMRECT,LOWORD(hit),LPARAM(&row));
            if(!PtInRect(&row,pos))return 0;
            app.select(LOWORD(hit));
        }
        app.popup(More,p);return 0;
    }
    return DefSubclassProc(hwnd,m,w,l);
}
inline LRESULT CALLBACK App::procedure(HWND hwnd,UINT m,WPARAM w,LPARAM l) {
    auto app=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if(m==WM_NCCREATE) {
        app=static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        app->window=hwnd;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,LONG_PTR(app));
    }
    if(!app) return DefWindowProcW(hwnd,m,w,l);
    try {return app->dispatch(m,w,l);}
    catch (const Failure& f){app->error(f.what);}
    catch (...) {app->error(L"无法完成此操作，请重试");}
    return 0;
}
inline LRESULT App::dispatch(UINT m,WPARAM w,LPARAM l) {
    if(m==taskbarRestart && taskbarRestart && !test){hasTray=false;installTray();return 0;}
    if(pointerEvent(window,m,w,l)) return 0;
    switch(m) {
        case WM_DELIVERY:{
            auto callback=worker.take();
            if(callback && !exiting) callback();
            return 0;
        }
        case WM_NCDESTROY:
            SetWindowLongPtrW(window,GWLP_USERDATA,0);
            break;
        case WM_DESTROY:
            if(!test) PostQuitMessage(0);
            return 0;
        case WM_ENDSESSION: if(w)shutdown();return 0;
        case WM_CLOSE:if(failed || (!test && !hasTray && !hotkey)) shutdown();else hide();return 0;
        case WM_HOTKEY:
            if(w==HotkeyId && !menuDepth && !transferring && IsWindowEnabled(window)){
                if(visible && GetForegroundWindow()==window) hide();else show();
            }
            return 0;
        case WM_REOPEN: if(IsWindowEnabled(window)) show();return 0;
        case WM_TRAY:{
            int action=LOWORD(l);
            if(action==NIN_SELECT || action==NIN_KEYSELECT) show();
            if(action==WM_CONTEXTMENU){
                POINT p{GET_X_LPARAM(w),GET_Y_LPARAM(w)};
                if(p.x==-1 && p.y==-1)GetCursorPos(&p);
                popup(ShowPanel,p);
            }
            return 0;
        }
        case WM_CLIPBOARDUPDATE:
            if(ready && listening) {tries=0;readClipboard();}
            return 0;
        case WM_TIMER:onTimer(w);return 0;
        case WM_GETMINMAXINFO:{
            auto mm=reinterpret_cast<MINMAXINFO*>(l);
            mm->ptMinTrackSize={px(418),px(425)};
            return 0;
        }
        case WM_DPICHANGED:{
            auto r=*reinterpret_cast<RECT*>(l);
            scale(LOWORD(w));
            SetWindowPos(window,nullptr,r.left,r.top,width(r),height(r),SWP_NOZORDER|SWP_NOACTIVATE);
            return 0;
        }
        case WM_SYSCOMMAND:
            if((w&0xfff0)==SC_MINIMIZE && hasTray) {hide();return 0;}
            break;
        case WM_SIZE:
            if (w!=SIZE_MINIMIZED && search) {
                position();
                if(visible){delay(ResizeDelay,145);delay(ThumbDelay,40);}
            }
            return 0;
        case WM_SETFOCUS:if(visible && !expanding && search) SetFocus(search);return 0;
        case WM_MEASUREITEM:
            if(w==List){reinterpret_cast<MEASUREITEMSTRUCT*>(l)->itemHeight=px(81);return TRUE;}
            break;
        case WM_DRAWITEM:{
            auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(l);
            if(item.CtlType==ODT_BUTTON){drawButton(item);return TRUE;}
            if(item.CtlID==List){drawRow(item);return TRUE;}
            break;
        }
        case WM_CTLCOLORLISTBOX:case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:
            if(reinterpret_cast<HWND>(l)==search) {
                SetDCBrushColor(HDC(w),ink::field);SetBkColor(HDC(w),ink::field);SetTextColor(HDC(w),ink::dark);
                return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
            }
            SetBkColor(HDC(w),ink::paper);SetTextColor(HDC(w),ink::dark);
            return reinterpret_cast<LRESULT>(GetStockObject(WHITE_BRUSH));
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:{
            PAINTSTRUCT ps{};
            HDC h=BeginPaint(window,&ps);
            if(width(ps.rcPaint)>0 && height(ps.rcPaint)>0) {
                PaintBuffer buffer(h,ps.rcPaint);draw(buffer.dc);
            }
            EndPaint(window,&ps);
            return 0;
        }
        case WM_PRINTCLIENT: draw(reinterpret_cast<HDC>(w));return 0;
        case WM_COMMAND:{
            int id=LOWORD(w),code=HIWORD(w);
            if(id==Search && code==EN_CHANGE && !changing && visible) {
                layoutButtons();redraw(layout.search);delay(FilterDelay,65);
            } else if(id==List && !changing) {
                if(code==LBN_SELCHANGE) select(int(SendMessageW(list,LB_GETCURSEL,0,0)));
                else if(code==LBN_DBLCLK) copy(true);
            } else if(id>=ClearQuery && id<ButtonEnd && code==BN_CLICKED) command(id);
            return 0;
        }
        case WM_MOUSEWHEEL:
            if(reading()) SendMessageW(body,m,w,l);
            else if(expanding) zoomBy(std::pow(1.16,double(GET_WHEEL_DELTA_WPARAM(w))/WHEEL_DELTA));
            else if(!filtered.empty()) SendMessageW(onBoard()?feed:list,m,w,l);
            return 0;
        case WM_SETCURSOR: {
            if (reinterpret_cast<HWND>(w)==window && LOWORD(l)==HTCLIENT && preview) {
                POINT p{};GetCursorPos(&p);ScreenToClient(window,&p);
                if(PtInRect(&layout.view,p)){
                    SetCursor(LoadCursorW(nullptr,expanding && zoomed?IDC_SIZEALL:IDC_HAND));return TRUE;
                }
            }
            break;
        }
        case WM_LBUTTONDOWN:{
            POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
            if(PtInRect(&layout.search,p) && !expanding) {SetFocus(search);return 0;}
            if(!onBoard() && selected() && selected()->image && PtInRect(&layout.view,p)) {
                if(!expanding || !zoomed || (w&MK_CONTROL)) armImage(window,p,*selected());
                else if(preview){ dragging=true; dragAt=p;panAt=pan;SetCapture(window); }
            }
            return 0;
        }
        case WM_LBUTTONDBLCLK:
            if(expanding && preview){
                if(zoomed){zoomed=false;pan={};}
                else {zoomed=true;zoom=1;pan={};}
                requestPreview();
                redraw(layout.view);redraw(layout.foot);
            }
            return 0;
        case WM_MOUSEMOVE:
            if(dragging) {
                pan={panAt.x+GET_X_LPARAM(l)-dragAt.x,panAt.y+GET_Y_LPARAM(l)-dragAt.y};
                redraw(layout.view);
            }
            return 0;
        case WM_LBUTTONUP: if(dragging){dragging=false;ReleaseCapture();}return 0;
        case WM_CAPTURECHANGED: dragging=false;break;
        case WM_CONTEXTMENU:
            if(reinterpret_cast<HWND>(w)==window && selected()){
                POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
                if(p.x==-1 && p.y==-1) GetCursorPos(&p);
                popup(More,p);return 0;
            }
            break;
    }
    return DefWindowProcW(window,m,w,l);
}
} // namespace sj
