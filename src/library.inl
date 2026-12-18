#pragma once
namespace sj {
inline void App::onReady(const Settings& settings) {
    opts=settings;
    ready=true;
    folderPath=opts.directory();
    clipboard.skipCurrent();
    listening=AddClipboardFormatListener(window)!=FALSE;
    if (!listening) error(L"剪贴板监听不可用，请退出后重新打开拾剪");
    if (!test) {
        bindKey(true);
        updateTray();
    }
    if (visible) {
        setWatch();
        reload(true);
        updateActions();
        redraw();
    }
}
inline void App::onError(Job kind,const wstring& why) {
    if(!ready) {
        failed=true;
        if(!visible) show();
    }
    if(kind==Job::Refresh) loading=false;
    if(kind==Job::Copy){ copying=false;copyKey.clear();updateActions();invalidate(Feed); }
    if(kind==Job::Thumbnail) return;
    error(why);
    redraw();
}
inline void App::setOptions(Settings next) {
    if (!ready) return;
    bool changedKey=opts.hotkey!=next.hotkey;
    bool changedFolder=opts.folderEnabled!=next.folderEnabled || opts.customFolder!=next.customFolder;
    bool reloadNeeded=changedFolder || opts.limit!=next.limit;
    if (opts.paused!=next.paused || opts.text!=next.text || opts.image!=next.image) {
        cancel(ReadRetry); clipboard.skipCurrent();
    }
    if(!worker.submit(Job::Write,[next](History& h){h.configure(next);})) {
        error(L"后台繁忙，设置未更改");return;
    }
    opts=move(next);
    if(changedKey && !test) bindKey(true);
    if(changedFolder) {
        folderPath=opts.directory();
        setWatch();
    }
    if(!test) updateTray();
    if(reloadNeeded && visible) reload(true);
    updateActions();
    redraw();
}
inline void App::stopWatching() {
    if(watching!=INVALID_HANDLE_VALUE) FindCloseChangeNotification(watching);
    watching=INVALID_HANDLE_VALUE;
    cancel(FolderDelay);
}
inline void App::setWatch() {
    stopWatching();
    if(!visible || !opts.folderEnabled || folderPath.empty()) return;
    watching=FindFirstChangeNotificationW(folderPath.c_str(),FALSE,
        FILE_NOTIFY_CHANGE_FILE_NAME|FILE_NOTIFY_CHANGE_SIZE|FILE_NOTIFY_CHANGE_LAST_WRITE);
}
inline void App::reload(bool first) {
    if(!visible || !ready) return;
    const auto token=++rosterToken;
    const auto settings=opts;
    loading=true;
    if (!worker.submit(Job::Refresh,[this,token,settings,first](History& h){
        auto snapshot=std::make_shared<Roster>(h.list(settings,[this,token]{ return rosterToken.load()!=token; }));
        if(rosterToken.load()!=token) return;
        worker.deliver([this,snapshot,token,first]{
            if(!visible || token!=rosterToken.load()) return;
            const bool jump=first || !listed || (current==0 && tab!=3 && query.empty() && !expanding &&
                              !menuDepth && IsWindowEnabled(window) &&
                              (onBoard()?stream.y==0:SendMessageW(list,LB_GETTOPINDEX,0,0)==0));
            wstring keep=(!jump && selected()) ? selected()->key() : L"";
            wstring anchor;
            if(!jump && tab!=1 && stream.first()<int(filtered.size()))
                anchor=entries[filtered[stream.first()]].key();
            loading=false;listed=true;
            folderCount=snapshot->fileCount;folderMissing=snapshot->folderMissing;tooMany=snapshot->fileLimit;
            entries=move(snapshot->entries);
            if(!folderMissing && opts.folderEnabled && watching==INVALID_HANDLE_VALUE) setWatch();
            filter(jump,keep,anchor);
        });
    })) {loading=false;error(L"后台繁忙，请按 F5 刷新");}
    redraw(layout.foot);
}
inline void App::filter(bool first,const wstring& keep,const wstring& anchor) {
    cancel(FilterDelay);
    auto input=windowText(search);
    if(input!=query) first=true;
    query=move(input);
    int oldTop=int(SendMessageW(list,LB_GETTOPINDEX,0,0));
    int index=first?0:std::max(0,current),anchorIndex=-1;
    int inner=stream.offsets.empty()?0:stream.y-stream.offsets[stream.first()];
    bool kept=false;
    if(feed) {resetStreamPress();streamHover({});}
    ++thumbToken;worker.cancelViews(false);requested.clear();
    changing=true;
    const bool suspendList=tab==1 && (GetWindowLongW(list,GWL_STYLE)&WS_VISIBLE);
    if(suspendList)SendMessageW(list,WM_SETREDRAW,FALSE,0);
    else ShowWindow(list,SW_HIDE);
    SendMessageW(list,LB_RESETCONTENT,0,0);
    filtered.clear();
    for(size_t i=0;i<entries.size();++i) {
        const auto& entry=entries[i];
        if (!entry.matches(tab,query)) continue;
        if(!first && ((!kept && !keep.empty()) || (anchorIndex<0 && !anchor.empty()))) {
            const auto key=entry.key();
            if(key==keep){index=int(filtered.size());kept=true;}
            if(key==anchor)anchorIndex=int(filtered.size());
        }
        if(tab==1) {
            auto name=entry.title();
            if(SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(name.c_str()))<0)continue;
        }
        filtered.push_back(i);
    }
    current=-1; hoverRow=-1;lastTop=-1;
    if(tab==1 && !first) SendMessageW(list,LB_SETTOPINDEX,std::max(0,oldTop),0);
    if(suspendList)SendMessageW(list,WM_SETREDRAW,TRUE,0);
    changing=false;
    if (expanding && !kept) {expanding=false;zoomed=false;SetFocus(search);}
    if(tab==1)stream=Stream{};
    else {
        if(first){stream.y=0;stream.wheel=0;}
        measureStream(true);
        if(anchorIndex>=0)stream.y=bound(stream.offsets[anchorIndex]+inner,0,stream.maxY());
    }
    select(index,true,false);
    position();
    if(!expanding && filtered.empty() && (GetFocus()==feed || GetFocus()==list))SetFocus(search);
    invalidate(List);invalidate(Feed);
    redraw();
    delay(ThumbDelay,10);
}
inline void App::switchTab(int next) {
    resetPress();resetStreamPress();dismissStatus();
    stream.done.clear();cancel(CopyFeedback);
    if(expanding) expanded(false);
    tab=bound(next,0,3);
    if(tab==2) cache.clear(); // A text-only session no longer needs image thumbnails.
    for(int i=All;i<=Favorites;++i) invalidate(i);
    filter(true);
    SetFocus(search);
}
inline void App::select(int index,bool force,bool reveal) {
    index=filtered.empty()?-1:bound(index,0,int(filtered.size())-1);
    if(!force && index==current) {if(reveal)revealRow(index);return;}
    current=index;
    if(tab==1 && int(SendMessageW(list,LB_GETCURSEL,0,0))!=index) SendMessageW(list,LB_SETCURSEL,index,0);
    auto e=selected();
    ++previewToken; cancel(PreviewDelay);
    imageError.clear(); preview.reset(); zoom=1; zoomed=false;pan={};
    if(onBoard()) {
        if(reveal)revealRow(index);
        auto text=e?e->title():L"剪贴板";
        SetWindowTextW(feed,text.c_str());
        if(GetFocus()==feed)NotifyWinEvent(EVENT_OBJECT_NAMECHANGE,feed,OBJID_CLIENT,CHILDID_SELF);
        invalidate(Feed);
        if(!force) {
            if(tab!=2)delay(ThumbDelay,18);
            return;
        }
    }
    if(expanding && (!e || !e->image)) {
        if(!e || e->damaged)expanded(false);
        else populateText();
    } else {
        if(GetWindowTextLengthW(body))SetWindowTextW(body,L"");
        ShowWindow(body,SW_HIDE);
        if(e && e->image && !onBoard()) delay(PreviewDelay,35);
    }
    updateActions();redraw();
    if(tab!=2)delay(ThumbDelay,18);
}
inline void App::populateText() {
    auto e=selected();
    if(e && !e->image && !e->damaged) {
        wstring display;
        display.reserve(e->text.size());
        for(size_t i=0;i<e->text.size();++i) {
            wchar_t ch=e->text[i];
            if(ch==L'\r') {
                display+=L"\r\n";
                if(i+1<e->text.size() && e->text[i+1]==L'\n') ++i;
            } else if(ch==L'\n') display+=L"\r\n";
            else display+=ch;
        }
        if(windowText(body)!=display) {
            SetWindowTextW(body,display.c_str());
            int found=query.empty()?-1:FindStringOrdinal(FIND_FROMSTART,display.data(),int(display.size()),query.data(),int(query.size()),TRUE);
            if(found>=0) {
                SendMessageW(body,EM_SETSEL,found,found+int(query.size()));
                // The reader can open before it owns the caret. Scroll by
                // wrapped lines so the match and some context are visible.
                int line=int(SendMessageW(body,EM_LINEFROMCHAR,found,0));
                int top=int(SendMessageW(body,EM_GETFIRSTVISIBLELINE,0,0));
                SendMessageW(body,EM_LINESCROLL,0,std::max(0,line-3)-top);
            } else SendMessageW(body,EM_SETSEL,0,0);
        }
    }
}
inline void App::requestPreview() {
    cancel(PreviewDelay);cancel(ResizeDelay);
    auto e=selected();
    if (!visible || onBoard() || !e || !e->image || width(layout.view)<=0 || height(layout.view)<=0) return;
    const auto ticket=++previewToken;
    const auto ref=e->reference();
    int maxW=std::min(2560,std::max(1,width(layout.view)-px(24)));
    int maxH=std::min(1800,std::max(1,height(layout.view)-px(24)));
    // A larger panel does not mean the user wants a full 4K allocation. Only
    // request native pixels at 100% or above, after the wheel has stopped.
    if(expanding && zoomed && preview) {
        const double f=std::min(zoom,1.0);
        maxW=std::max(1,int(std::ceil(preview->originalWidth*f)));
        maxH=std::max(1,int(std::ceil(preview->originalHeight*f)));
    }
    if(preview && imageError.empty()){
        const auto wanted=fitSize(preview->originalWidth,preview->originalHeight,maxW,maxH);
        if(int(preview->width)==wanted.cx && int(preview->height)==wanted.cy) return;
    }
    if(!worker.submit(Job::Preview,[this,ticket,ref,maxW,maxH](History& h) {
        auto image=std::make_shared<Picture>();
        wstring why;
        try { *image=h.load(ref,maxW,maxH); image->flatten(); }
        catch(const Failure& f) {why=f.what;image.reset();}
        worker.deliver([this,ticket,image,why]{
            if(!visible || ticket!=previewToken) return;
            imageError=why; preview=image;
            updateActions();
            redraw(layout.header);redraw(layout.view);redraw(layout.foot);
        });
    })) { imageError=L"后台繁忙，请按 F5 重试"; redraw(layout.view); }
}
inline void App::requestThumbs() {
    cancel(ThumbDelay);
    if (!visible || expanding || tab==2 || filtered.empty()) return;
    const int start=onBoard()?stream.first():std::max(0,int(SendMessageW(list,LB_GETTOPINDEX,0,0)));
    if (start!=lastTop) {
        lastTop=start;
        ++thumbToken;
        worker.cancelViews(false);
        requested.clear();
    }
    const unsigned ticket=thumbToken;
    int end=std::min(int(filtered.size()),start+(layout.bar-layout.listTop)/std::max(1,layout.row)+2);
    if(onBoard() && !stream.offsets.empty())
        end=std::min(int(filtered.size()),stream.at(std::min(stream.offsets.back()-1,stream.y+stream.h-1))+2);
    for (int i=start;i<end;++i) {
        const auto& e=entries[filtered[i]];
        if(!e.image) continue;
        const auto key=e.key();
        if (cache.count(key) || requested.count(key)) continue;
        requested.insert(key);
        int w=std::min(px(126),320), h=std::min(px(78),208);
        auto ref=e.reference();
        if(!worker.submit(Job::Thumbnail,[this,ref,key,ticket,w,h](History& db) {
            auto p=std::make_shared<Picture>();
            try { *p=db.load(ref,w,h); p->flatten(); }
            catch(const Failure&) { p.reset(); }
            worker.deliver([this,key,p,ticket] {
                if(!visible || ticket!=thumbToken) return;
                requested.erase(key);
                if(cache.size()>=32) {
                    auto old=std::min_element(cache.begin(),cache.end(),[](const auto& a,const auto& b){
                        return a.second.used<b.second.used;
                    });
                    if (old!=cache.end()) cache.erase(old);
                }
                cache[key]=Tile{p,GetTickCount64()};
                if(onBoard()) {
                    for(int j=stream.first();j<int(filtered.size()) && stream.offsets[j]<stream.y+stream.h;++j) {
                        if(entries[filtered[j]].key()!=key)continue;
                        RECT row=stream.row(j);InvalidateRect(feed,&row,FALSE);break;
                    }
                    return;
                }
                int top=int(SendMessageW(list,LB_GETTOPINDEX,0,0));
                for(int j=std::max(0,top); j<int(filtered.size()) && j<=top+64;++j) {
                    if(entries[filtered[j]].key()!=key) continue;
                    RECT row{};
                    if (SendMessageW(list,LB_GETITEMRECT,j,reinterpret_cast<LPARAM>(&row))!=LB_ERR)
                        InvalidateRect(list,&row,FALSE);
                    break;
                }
            });
        })) requested.erase(key);
    }
}
inline void App::releaseVisuals() {
    resetStreamPress();streamHover({});
    cancel(CopyFeedback);stream=Stream{};copyKey.clear();
    ++rosterToken; ++previewToken; ++thumbToken;
    for(auto id:{FilterDelay,FolderDelay,PreviewDelay,ThumbDelay,ResizeDelay,MessageExpiry}) cancel(id);
    worker.cancelViews(true);
    if(ready) worker.submit(Job::Write,[](History& db){db.release();});
    changing=true;
    SetWindowTextW(search,L""); SetWindowTextW(body,L"");SetWindowTextW(feed,L"");
    SendMessageW(list,LB_RESETCONTENT,0,0);
    changing=false;
    for(auto& e:entries) if(!e.text.empty()) SecureZeroMemory(e.text.data(),e.text.size()*2);
    vector<Entry>().swap(entries);
    vector<size_t>().swap(filtered);
    preview.reset();cache.clear();requested.clear();
    current=-1;lastTop=-1;hoverRow=-1;
    expanding=false;zoomed=false;dragging=false;listed=false;loading=false;
    query.clear();notice.clear();imageError.clear();
    ShowWindow(body,SW_HIDE); ShowWindow(list,SW_HIDE);ShowWindow(feed,SW_HIDE);
}
inline void App::readClipboard() {
    cancel(ReadRetry);
    if (!ready || !listening || opts.paused) return;
    auto data=std::make_shared<Capture>();
    auto result=clipboard.read(window,opts,*data);
    if(result==Clipboard::Busy) {
        if(++tries<=12) delay(ReadRetry,20+tries*8);
        else error(L"剪贴板被占用，未能记录本次复制");
        return;
    }
    if(result!=Clipboard::Collected) return;
    const int limit=opts.limit;
    if(!worker.submit(Job::Write,[this,data,limit](History& history){
        history.add(*data,limit);
        worker.deliver([this]{ if(visible) reload(); });
    },data->data.size())) error(L"连续复制的内容过大，本次未保存");
}
inline void App::copy(bool hideWhenDone) {
    auto e=selected();
    if(!e || e->damaged || copying) return;
    if(e->image && !imageError.empty()){
        cache.erase(e->key());
        imageError.clear();
        requestPreview();
        requestThumbs();
        updateActions();
        redraw(layout.view);
        return;
    }
    copyKey=e->key();
    copying=true;writeTries=0;
    if(!e->image) {
        outgoing=std::make_shared<Outgoing>();
        outgoing->text=e->text;
        outgoing->hide=hideWhenDone;
        publish();
        return;
    }
    if(onBoard())invalidate(Feed);
    else status(L"正在准备原图…",ink::muted,0);
    updateActions();
    auto ref=e->reference();
    if (!worker.submit(Job::Copy,[this,ref,hideWhenDone](History& h){
        auto readyData=std::make_shared<Outgoing>(copyImage(h,ref,hideWhenDone));
        worker.deliver([this,readyData]{
            if(!visible){copying=false;return;}
            outgoing=readyData;
            publish();
        });
    })) { copying=false;copyKey.clear();updateActions();invalidate(Feed);error(L"后台繁忙，请稍后重试"); }
}
inline void App::publish() {
    cancel(WriteRetry);
    if(!outgoing) return;
    try {
        if(!clipboard.publish(window,*outgoing)) {
            if(++writeTries<10) { delay(WriteRetry,40); return; }
            throw Failure(L"剪贴板被占用，请再复制一次");
        }
        const bool close=outgoing->hide;
        const bool image=outgoing->text.empty();
        const bool file=!outgoing->file.empty();
        outgoing.reset();
        copying=false;
        updateActions();
        if(close) hide();
        else if(onBoard() && !copyKey.empty()){
            dismissStatus();
            stream.done=copyKey;invalidate(Feed);delay(CopyFeedback,1300);
        } else status(file?L"已复制文件":image?L"已复制图片":L"已复制文字",ink::accent,1500);
        copyKey.clear();
    } catch(const Failure& f) {
        copying=false;outgoing.reset();copyKey.clear();updateActions();invalidate(Feed);error(f.what);
    }
}
} // namespace sj
