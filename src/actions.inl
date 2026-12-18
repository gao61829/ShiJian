#pragma once
namespace sj {
inline void App::status(wstring message,COLORREF color,int ms) {
    notice=move(message);noticeColor=color;
    cancel(MessageExpiry);
    if(visible && ms) delay(MessageExpiry,ms);
    redraw(layout.foot);invalidate(Feed);
}
inline void App::dismissStatus() {
    if(notice.empty())return;
    notice.clear();cancel(MessageExpiry);
    redraw(layout.foot);invalidate(Feed);
}
inline void App::bindKey(bool notify) {
    if(hotkey) UnregisterHotKey(window,HotkeyId);
    hotkey=false;
    if(opts.hotkey==3) return;
    static const UINT mods[]={MOD_CONTROL|MOD_ALT,MOD_CONTROL|MOD_SHIFT,MOD_ALT};
    hotkey=RegisterHotKey(window,HotkeyId,mods[opts.hotkey]|MOD_NOREPEAT,opts.hotkey==1?VK_SPACE:'V')!=FALSE;
    if(notify && !hotkey) error(L"快捷键被占用，请在设置中更换。也可点击托盘图标唤出");
}
inline NOTIFYICONDATAW trayInfo(HWND window) {
    NOTIFYICONDATAW n{};
    n.cbSize=sizeof(n);n.hWnd=window;n.uID=1;
    return n;
}
inline void App::updateTray() {
    if(!hasTray || test) return;
    auto n=trayInfo(window);
    n.uFlags=NIF_TIP|NIF_SHOWTIP;
    wstring name=L"拾剪";
    if(opts.paused || (!opts.image && !opts.text)) name+=L" · 已暂停";
    if(hotkey) name+=wstring(L"  (")+hotkeyNames[opts.hotkey]+L")";
    lstrcpynW(n.szTip,name.c_str(),int(std::size(n.szTip)));
    Shell_NotifyIconW(NIM_MODIFY,&n);
}
inline void App::installTray() {
    if(test) return;
    auto n=trayInfo(window);
    n.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP|NIF_SHOWTIP;
    n.uCallbackMessage=WM_TRAY;
    n.hIcon=smallIcon;
    lstrcpynW(n.szTip,AppName,int(std::size(n.szTip)));
    if (Shell_NotifyIconW(NIM_ADD,&n)) {
        n.uVersion=NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION,&n);
        hasTray=true;cancel(RetryTray);updateTray();
    } else {
        hasTray=false;
        delay(RetryTray,5000);
    }
}
inline void App::toggleStar() {
    if(!selected()) return;
    auto entry=selected()->reference();
    const bool star=!entry.star;
    int maxItems=opts.limit;
    if(!worker.submit(Job::Write,[this,entry,star,maxItems](History& h){
        h.star(entry,star,maxItems);
        worker.deliver([this,star]{
            reload();
            status(star?L"已加入收藏":L"已取消收藏");
        });
    })) error(L"后台繁忙，请稍后再试");
}
inline void App::removeItem() {
    if(!selected()) return;
    auto e=selected()->reference();
    auto prompt=!e.path.empty()?
        (e.id?L"移除这条剪贴板记录并隐藏对应截图？\n原图仍保留在截图文件夹中。":
              L"从拾剪列表中隐藏这张截图？\n原图不会删除，可在设置里恢复显示。"):
        L"从拾剪移除这条记录？移除后无法恢复。";
    if(MessageBoxW(window,prompt,AppName,MB_ICONQUESTION|MB_OKCANCEL|MB_DEFBUTTON2)!=IDOK) return;
    if(!worker.submit(Job::Write,[this,e](History& h){
        h.remove(e);
        worker.deliver([this,e]{
            cache.erase(e.key());
            reload(); status(e.path.empty()?L"记录已移除":L"已从列表隐藏，原图仍在文件夹中");
        });
    })) error(L"后台繁忙，请稍后再试");
}
inline void App::chooseFolder() {
    ComPtr<IFileOpenDialog> picker;
    auto msg=L"无法打开文件夹选择器";
    check(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_IFileOpenDialog,
                         reinterpret_cast<void**>(picker.GetAddressOf())),msg);
    DWORD flags=0;
    picker->GetOptions(&flags);
    picker->SetOptions(flags|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|FOS_DONTADDTORECENT);
    picker->SetTitle(L"选择截图文件夹（仅读取这一层的图片）");
    if(FAILED(picker->Show(window))) return;
    ComPtr<IShellItem> item;
    check(picker->GetResult(item.GetAddressOf()),msg);
    PWSTR path=nullptr;
    check(item->GetDisplayName(SIGDN_FILESYSPATH,&path),msg);
    auto next=opts;
    next.customFolder=path;CoTaskMemFree(path);
    next.folderEnabled=true;
    setOptions(next);
    status(L"已切换截图文件夹");
}
inline void App::exportImage() {
    if (!selected() || !selected()->image) return;
    auto e=selected()->reference();
    wchar_t file[32768]{};
    auto time=localTime(e.stamp);
    swprintf(file,std::size(file),L"截图-%04u%02u%02u-%02u%02u%02u.png",
        time.wYear,time.wMonth,time.wDay,time.wHour,time.wMinute,time.wSecond);
    OPENFILENAMEW of{};
    of.lStructSize=sizeof(of);of.hwndOwner=window;of.lpstrFile=file;of.nMaxFile=DWORD(std::size(file));
    of.lpstrTitle=L"图片另存为";of.lpstrFilter=L"PNG 图片 (*.png)\0*.png\0\0";of.lpstrDefExt=L"png";
    of.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_OVERWRITEPROMPT|OFN_DONTADDTORECENT;
    if (!GetSaveFileNameW(&of)) return;
    const wstring path(file);
    if(_wcsicmp(PathFindExtensionW(path.c_str()),L".png")!=0) { error(L"文件名需要以 .png 结尾");return; }
    if(!e.path.empty() && !_wcsicmp(e.path.c_str(),path.c_str())) {error(L"请选择与原图不同的文件名");return;}
    if(!worker.submit(Job::Write,[this,e,path](History& h){
        auto png=e.id ? h.stored(e.id) : h.pictures().encode(h.load(e));
        savePng(path,png);
        worker.deliver([this]{status(L"图片已另存为 PNG");});
    })) error(L"后台繁忙，请稍后再试");
}
inline void App::fileLocation() {
    if(!selected() || selected()->path.empty()) return;
    auto path=selected()->path;
    auto pidl=ILCreateFromPathW(path.c_str());
    HRESULT hr=pidl?SHOpenFolderAndSelectItems(pidl,0,nullptr,0):E_FAIL;
    if(pidl) ILFree(pidl);
    if(FAILED(hr)) error(L"无法定位文件，可能已被移动");
}
static constexpr auto runKey=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static constexpr auto runValue=L"ShiJianClipboard";
inline bool App::startup() const {
    if(test) return false;
    wchar_t value[2048]{};
    DWORD size=sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER,runKey,runValue,RRF_RT_REG_SZ,nullptr,value,&size)==ERROR_SUCCESS &&
        wstring(value)==L"\""+exePath()+L"\" --tray";
}
inline void App::setStartup(bool on) {
    if(test) return;
    HKEY key=nullptr;
    if(RegCreateKeyExW(HKEY_CURRENT_USER,runKey,0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS) {
        error(L"无法更改登录启动设置");return;
    }
    const auto value=L"\""+exePath()+L"\" --tray";
    LSTATUS rc=on?RegSetValueExW(key,runValue,0,REG_SZ,reinterpret_cast<const BYTE*>(value.c_str()),DWORD((value.size()+1)*2)):
                   RegDeleteValueW(key,runValue);
    RegCloseKey(key);
    if(rc!=ERROR_SUCCESS) error(L"无法更改登录启动设置");
    else status(on?L"已开启登录时在托盘启动":L"已关闭登录启动");
}
inline void App::help() {
    wstring hot=hotkey ? wstring(hotkeyNames[opts.hotkey])+L" 或点击托盘图标" : L"点击托盘图标";
    wstring text=L"拾剪   1.2\n\n"+hot+L"唤出窗口，输入关键词即可搜索。\n"
        L"上下滑动浏览，点右侧复制图标取用整条，点垃圾桶确认移除。\n"
        L"点「全文」或选中后按空格键查看，选中文字可用 Ctrl + C 复制。\n"
        L"↑ ↓  选择     Enter / 双击  复制并收起     Ctrl + V  粘贴\n"
        L"Ctrl + 1 ～ 4  切换分类     Ctrl + D  收藏     F5  刷新\n"
        L"按住图片行或预览拖到其他窗口，Esc 取消。单击预览放大。\n"
        L"滚轮缩放后可拖动平移，按住 Ctrl 再拖可导出图片。\n"
        L"只有剪贴板记录的图片拖出时会生成临时 PNG，约 30 分钟后或退出时清理。\n\n"
        L"剪贴板记录仅在程序运行时收集，正文和图片由当前 Windows 账户加密。\n"
        L"复制密码、验证码等敏感内容前，请点击「记录中」暂停。\n"
        L"暂停只影响剪贴板。截图文件夹可在设置中单独关闭。\n\n"
        L"近期记录上限为 "+to_wstring(opts.limit)+L" 条，另有容量限制。收藏不会被自动清理。\n"
        L"文件夹里的图片只做索引，移除记录不会删除原图。\n"
        L"关闭窗口后保留在托盘。彻底退出请使用设置或托盘菜单。";
    MessageBoxW(window,text.c_str(),L"如何使用拾剪",MB_OK|MB_ICONINFORMATION);
}
inline void App::popup(int source,POINT pt) {
    auto menu=CreatePopupMenu();
    if(!menu) return;
    auto add=[](HMENU m,int cmd,const wstring& str,bool checked=false,bool enabled=true) {
        AppendMenuW(m,MF_STRING|(checked?MF_CHECKED:0)|(enabled?0:MF_GRAYED),cmd,str.c_str());
    };
    auto line=[](HMENU m) { AppendMenuW(m,MF_SEPARATOR,0,nullptr); };
    auto sub=[&](HMENU child,const wstring& name){ AppendMenuW(menu,MF_POPUP,UINT_PTR(child),name.c_str()); };
    const bool stopped=opts.paused || (!opts.image && !opts.text);
    if(source==ShowPanel) {
        add(menu,ShowPanel,L"打开拾剪");
        add(menu,Record,stopped?L"继续记录剪贴板":L"暂停记录剪贴板",false,ready);
        add(menu,OpenFolder,L"打开截图文件夹");
        line(menu);add(menu,Quit,L"退出拾剪");
    } else if(source==More) {
        auto e=selected();
        if(!e){DestroyMenu(menu);return;}
        add(menu,Primary,e->image?L"复制图片":L"复制文字",false,!e->damaged && !copying);
        if(!expanding)add(menu,Expand,e->image?L"放大预览\tSpace":L"查看全文\tSpace",false,!e->damaged);
        add(menu,Star,e->star?L"取消收藏\tCtrl+D":L"加入收藏\tCtrl+D");
        if(e->image) {
            add(menu,SaveAs,L"另存为 PNG…");
            if(!e->path.empty()){
                add(menu,CopyFileItem,L"复制为文件");
                add(menu,CopyPath,L"复制文件路径");
                add(menu,Locate,L"在文件夹中显示");
            }
        }
        line(menu);add(menu,RemoveItem,e->id?L"移除记录…\tDel":L"从列表隐藏…\tDel");
    } else {
        if(ready){
            add(menu,ToggleText,L"记录复制的文字",opts.text);
            add(menu,ToggleImages,L"记录剪贴板图片",opts.image);
            line(menu);
            HMENU folders=CreatePopupMenu();
            add(folders,EnableFolder,L"同时显示文件夹中的图片",opts.folderEnabled);
            add(folders,OpenFolder,L"打开当前文件夹");
            add(folders,ChooseFolder,L"选择截图文件夹…");
            add(folders,ResetFolder,L"使用系统截图文件夹",opts.customFolder.empty());
            line(folders);add(folders,RestoreFiles,L"恢复显示已隐藏的图片");
            sub(folders,L"截图文件夹");
            HMENU shortcuts=CreatePopupMenu();
            for(int i=0;i<4;++i) add(shortcuts,HotkeyFirst+i,hotkeyNames[i],opts.hotkey==i);
            sub(shortcuts,L"唤出快捷键");
            HMENU sizes=CreatePopupMenu();
            for(int i=0;i<3;++i) add(sizes,CountFirst+i,to_wstring(limits[i])+L" 条",opts.limit==limits[i]);
            sub(sizes,L"未收藏的剪贴板记录");
            add(menu,AutoStart,L"登录时在托盘启动",startup());
            line(menu);
            add(menu,Refresh,L"刷新列表\tF5");
            add(menu,ClearHistory,L"清空未收藏的剪贴板记录…");
            line(menu);
        }
        add(menu,Usage,L"使用说明与隐私\tF1");add(menu,Quit,L"退出拾剪");
    }
    const auto target=source==More && selected()?selected()->key():wstring{};
    SetForegroundWindow(window);
    ++menuDepth;
    int result=TrackPopupMenuEx(menu,TPM_RIGHTBUTTON|TPM_RETURNCMD|TPM_NONOTIFY|
            (source==Options?TPM_RIGHTALIGN:TPM_LEFTALIGN),pt.x,pt.y,window,nullptr);
    --menuDepth;
    DestroyMenu(menu);
    PostMessageW(window,WM_NULL,0,0);
    if(result && !target.empty() && (!selected() || selected()->key()!=target)) {
        error(L"记录已变化，请重新选择");
        return;
    }
    if(result) command(result);
}
inline void App::command(int action) {
    auto next=opts;
    if(action>=All && action<=Favorites) {switchTab(action-All);return;}
    if(action>=HotkeyFirst && action<HotkeyFirst+4){next.hotkey=action-HotkeyFirst;setOptions(next);return;}
    if(action>=CountFirst && action<CountFirst+3){
        next.limit=limits[action-CountFirst];
        if(next.limit<opts.limit && MessageBoxW(window,L"超出新数量的旧记录将被清理，收藏和截图原文件不受影响。\n确定缩小记录上限？",
                AppName,MB_OKCANCEL|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDOK) return;
        setOptions(next);return;
    }
    switch(action) {
        case ShowPanel: show(); break;
        case ClearQuery: SetWindowTextW(search,L"");filter(true); SetFocus(search); break;
        case Record:
            if(!next.image && !next.text){next.image=next.text=true;next.paused=false;}
            else next.paused=!next.paused;
            setOptions(next);
            status(next.paused?L"已暂停记录剪贴板，文件夹中的截图仍可查看":L"已继续记录剪贴板");
            break;
        case Options: case More: {
            RECT r{};GetWindowRect(buttons[action],&r);
            popup(action,{action==Options?r.right:r.left,r.bottom+px(3)}); break;
        }
        case Star: toggleStar();break;
        case Primary: copy(false); break;
        case Secondary: if(selected() && !selected()->path.empty()) fileLocation(); else exportImage(); break;
        case Expand: expanded(true); break;
        case Back: expanded(false);break;
        case ToggleText: next.text=!next.text;setOptions(next);break;
        case ToggleImages: next.image=!next.image;setOptions(next);break;
        case EnableFolder:next.folderEnabled=!next.folderEnabled;setOptions(next);break;
        case ChooseFolder:chooseFolder();break;
        case ResetFolder:next.folderEnabled=true;next.customFolder.clear();setOptions(next);break;
        case RestoreFiles:
            worker.submit(Job::Write,[this](History& h){h.restoreHidden();worker.deliver([this]{reload();status(L"已恢复显示隐藏的截图");});});
            break;
        case ClearHistory:
            if(MessageBoxW(window,L"清空所有未收藏的剪贴板记录？\n收藏、系统剪贴板当前内容和截图文件夹里的原图将保留。",AppName,
                MB_OKCANCEL|MB_DEFBUTTON2|MB_ICONWARNING)==IDOK) {
                worker.submit(Job::Write,[this](History& h){
                    h.clearRecent();
                    worker.deliver([this]{cache.clear();reload(true);status(L"未收藏的剪贴板记录已清空");});
                });
            }
            break;
        case RemoveItem:removeItem();break;
        case OpenFolder:
            if(folderPath.empty() || !PathIsDirectoryW(folderPath.c_str())) {
                if(!visible) show();
                error(L"找不到截图文件夹，请在设置中选择目录");break;
            }
            if(INT_PTR(ShellExecuteW(window,L"open",folderPath.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)
                error(L"无法打开截图文件夹");
            break;
        case SaveAs:exportImage();break;
        case Locate:fileLocation();break;
        case CopyPath:case CopyFileItem:
            if(selected() && !selected()->path.empty() && !copying){
                copyKey.clear();writeTries=0;
                outgoing=std::make_shared<Outgoing>();
                if(action==CopyFileItem) outgoing->file=selected()->path;
                else outgoing->text=selected()->path;
                copying=true;writeTries=0;publish();
            }
            break;
        case Refresh:
            cache.clear();lastTop=-1;setWatch();reload();break;
        case AutoStart:setStartup(!startup());break;
        case Usage: help();break;
        case Quit: shutdown();break;
    }
}
} // namespace sj
