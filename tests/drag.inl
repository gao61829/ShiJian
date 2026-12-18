// Uses the real native input handlers, source and data object. Only the physical
// pointer loop is substituted in the noninteractive test desktop.
namespace drag_tests {
struct Medium {
    STGMEDIUM data{};
    Medium(IDataObject* sender,CLIPFORMAT format) {
        FORMATETC request{format,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL};
        VERIFY(sender->QueryGetData(&request)==S_OK);
        auto hr=sender->GetData(&request,&data);
        VERIFY(hr==S_OK && data.tymed==TYMED_HGLOBAL && data.hGlobal);
    }
    Bytes bytes() const {
        auto p=static_cast<const BYTE*>(GlobalLock(data.hGlobal));
        VERIFY(p!=nullptr);
        Bytes value(p,p+GlobalSize(data.hGlobal));
        GlobalUnlock(data.hGlobal);
        return value;
    }
    ~Medium(){ReleaseStgMedium(&data);}
};
// Ask Windows' real filesystem drop target to copy an item into a fresh fixture
// directory. No Explorer window, external application or user folder is needed.
static void toFolder(App& app,const wstring& path,const wstring& destination) {
    VERIFY(CreateDirectoryW(destination.c_str(),nullptr));
    auto input=dragObject(path);
    ComPtr<IShellItem> folder;
    VERIFY(SUCCEEDED(SHCreateItemFromParsingName(destination.c_str(),nullptr,IID_IShellItem,
                                                  reinterpret_cast<void**>(folder.GetAddressOf()))));
    ComPtr<IDropTarget> receiver;
    auto bind=folder->BindToHandler(nullptr,BHID_SFUIObject,IID_IDropTarget,
                                    reinterpret_cast<void**>(receiver.GetAddressOf()));
    if(FAILED(bind)) printf("Shell BindToHandler 0x%08lx\n",bind);
    VERIFY(SUCCEEDED(bind) && receiver);
    POINTL cursor{1,1};
    DWORD allowed=DROPEFFECT_COPY;
    HRESULT hr=receiver->DragEnter(input.Get(),MK_LBUTTON,cursor,&allowed);
    if(FAILED(hr) || !(allowed&DROPEFFECT_COPY))printf("Shell DragEnter 0x%08lx effect %lu\n",hr,allowed);
    VERIFY(SUCCEEDED(hr) && (allowed&DROPEFFECT_COPY));
    allowed=DROPEFFECT_COPY;
    VERIFY(SUCCEEDED(receiver->DragOver(MK_LBUTTON,cursor,&allowed)) && (allowed&DROPEFFECT_COPY));
    allowed=DROPEFFECT_COPY;
    hr=receiver->Drop(input.Get(),0,cursor,&allowed);
    if(FAILED(hr)) printf("Shell Drop 0x%08lx effect %lu\n",hr,allowed);
    VERIFY(SUCCEEDED(hr));
    const auto output=join(destination,leafName(path));
    pump(app,6000,[&]{return PathFileExistsW(output.c_str())!=FALSE;});
    VERIFY(PathFileExistsW(path.c_str()));
    Pictures p;
    auto from=p.file(path),to=p.file(output);
    VERIFY(to.width==from.width && to.height==from.height && to.pixels==from.pixels);
    printf("Windows filesystem drop accepted original %u x %u and kept source\n",from.width,from.height);
}
struct Observations {
    int calls=0;
    bool cancel=false,pixels=true,ok=false;
    wstring path;
    UINT w=0,h=0;
    ComPtr<IDataObject> retained;
    bool retain=false;
} observed;

static HRESULT WINAPI receive(IDataObject* item,IDropSource* source,DWORD effects,DWORD* result) {
    ++observed.calls;
    observed.ok=false;
    *result=DROPEFFECT_NONE;
    VERIFY(effects==DROPEFFECT_COPY);
    VERIFY(source->QueryContinueDrag(FALSE,MK_LBUTTON)==S_OK);
    VERIFY(source->QueryContinueDrag(TRUE,MK_LBUTTON)==DRAGDROP_S_CANCEL);
    VERIFY(source->QueryContinueDrag(FALSE,0)==DRAGDROP_S_DROP);
    VERIFY(source->QueryContinueDrag(FALSE,MK_LBUTTON|MK_RBUTTON)==DRAGDROP_S_CANCEL);
    Medium files(item,CF_HDROP);
    auto hdrop=static_cast<HDROP>(files.data.hGlobal);
    VERIFY(DragQueryFileW(hdrop,0xffffffffu,nullptr,0)==1);
    wchar_t path[1024]{};
    VERIFY(DragQueryFileW(hdrop,0,path,1024)>0);
    observed.path=path;
    VERIFY(PathFileExistsW(path));
    Medium preferred(item,CLIPFORMAT(RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT)));
    auto effect=preferred.bytes();DWORD value=0;
    VERIFY(effect.size()>=4);
    memcpy(&value,effect.data(),4);
    VERIFY(value==DROPEFFECT_COPY);
    if(observed.pixels) {
        const auto png=CLIPFORMAT(RegisterClipboardFormatW(L"PNG"));
        ComPtr<IEnumFORMATETC> types;
        VERIFY(item->EnumFormatEtc(DATADIR_GET,types.GetAddressOf())==S_OK);
        FORMATETC format{};ULONG n=0;
        bool hasFile=false,hasImage=false,hasPng=false;
        while(types->Next(1,&format,&n)==S_OK && n==1) {
            if(format.cfFormat==CF_HDROP) hasFile=true;
            if(format.cfFormat==CF_DIB) hasImage=true;
            if(format.cfFormat==png) hasPng=true;
            CoTaskMemFree(format.ptd);format.ptd=nullptr;
        }
        VERIFY(hasFile && hasImage && hasPng);
        auto rgba=Pictures().png(Medium(item,png).bytes());
        auto dib=Picture::fromDib(Medium(item,CF_DIB).bytes());
        observed.w=rgba.width;observed.h=rgba.height;
        rgba.flatten();
        VERIFY(dib.width==rgba.width && dib.height==rgba.height && dib.pixels==rgba.pixels);
    }
    if(observed.retain) observed.retained=item;
    observed.ok=true;
    if(observed.cancel) return DRAGDROP_S_CANCEL;
    *result=DROPEFFECT_COPY;
    return DRAGDROP_S_DROP;
}
struct FakeLoop {
    App& a;
    DWORD seq=GetClipboardSequenceNumber();
    explicit FakeLoop(App& app):a(app){a.performDrop=receive;observed=Observations{};}
    ~FakeLoop(){a.performDrop=DoDragDrop;observed.retained.Reset();}
    void verifyUnchanged() {
        VERIFY(seq==GetClipboardSequenceNumber());
        VERIFY(!a.transferring && !a.pressedImage && a.visible && !a.copying);
    }
};
// The private window station has no physical pointer. Queue Escape for its own
// window so Windows OLE calls the same source as an interactive cancellation.
static HRESULT WINAPI cancelInOle(IDataObject* data,IDropSource* source,DWORD effects,DWORD* result) {
    auto owner=GetFocus();
    if(!owner || GetWindowThreadProcessId(owner,nullptr)!=GetCurrentThreadId() ||
       !PostMessageW(owner,WM_KEYDOWN,VK_ESCAPE,1)) return E_FAIL;
    auto hr=DoDragDrop(data,source,effects,result);
    observed.ok=(hr==DRAGDROP_S_CANCEL && *result==DROPEFFECT_NONE);
    return hr;
}
static void drag(HWND source,int x,int y,WPARAM modifiers=0) {
    auto keys=MK_LBUTTON|modifiers;
    SendMessageW(source,WM_LBUTTONDOWN,keys,MAKELPARAM(x,y));
    SendMessageW(source,WM_MOUSEMOVE,keys,MAKELPARAM(x+28,y+24));
    SendMessageW(source,WM_LBUTTONUP,modifiers,MAKELPARAM(x+28,y+24));
}
static void originals(App& a,const wstring& root) {
    FakeLoop loop(a);
    auto original=a.selected()->path;
    VERIFY(!original.empty() && a.preview);
    int x=a.layout.view.left+100,y=a.layout.view.top+80;
    SendMessageW(a.window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
    VERIFY(a.pressedImage==a.window && !a.expanding);
    SendMessageW(a.window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x+1,y));
    VERIFY(!observed.calls && !a.expanding);
    SendMessageW(a.window,WM_LBUTTONUP,0,MAKELPARAM(x+1,y));
    VERIFY(!observed.calls && a.expanding);
    waitImage(a);
    press(a,VK_ESCAPE,a.window);
    waitImage(a);
    drag(a.window,x,y);
    VERIFY(observed.calls==1 && observed.ok && observed.path==original && observed.w==1200 && observed.h==740);
    VERIFY(!a.expanding && PathFileExistsW(original.c_str()));
    toFolder(a,original,join(root,L"接收原文件"));
    loop.verifyUnchanged();
    auto second=a.entries[a.filtered.at(1)].path;
    VERIFY(!second.empty() && second!=original);
    drag(a.list,48,a.layout.row+25);
    VERIFY(observed.calls==2 && observed.ok && observed.path==second && observed.w==1180 && observed.h==759);
    VERIFY(a.selected()->path==second);
    loop.verifyUnchanged();
    // Selection changes during a pending click must not substitute a different source.
    SendMessageW(a.list,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(46,25));
    VERIFY(a.pressedImage==a.list && a.selected()->path==original);
    a.select(2);
    SendMessageW(a.list,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(74,35));
    VERIFY(observed.calls==3 && observed.path==original && observed.ok);
    SendMessageW(a.list,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(41,25));
    SendMessageW(a.list,WM_CANCELMODE,0,0);
    VERIFY(!a.pressedImage && observed.calls==3);
    VERIFY(a.imageRow({40,a.layout.row*5+22})==-1);
    a.select(0);waitImage(a);
    a.expanded(true);waitImage(a);
    a.zoomBy(1.65);
    drag(a.window,380,280);
    VERIFY(observed.calls==3 && a.pan.x!=0);
    drag(a.window,380,280,MK_CONTROL);
    VERIFY(observed.calls==4 && observed.ok && observed.path==original);
    a.expanded(false);waitImage(a);
    observed.cancel=true;
    observed.pixels=false;
    auto initial=UsageSample();
    for(int i=0;i<18;++i) drag(a.window,x,y);
    VERIFY(observed.calls==22 && observed.ok && PathFileExistsW(original.c_str()));
    pump(a,80);
    auto after=UsageSample();
    printf("Repeated source drag: GDI %lu -> %lu, USER %lu -> %lu\n",initial.gdi,after.gdi,initial.user,after.user);
    VERIFY(after.gdi<=initial.gdi+5 && after.user<=initial.user+5);
    loop.verifyUnchanged();
    a.notice.clear();
    printf("Original files: preview, thumbnail, zoom, selection stability, copy-only and cancellation OK\n");
}
static void clipboardOnly(App& a,const wstring& root) {
    FakeLoop loop(a);
    auto e=a.selected()->reference();
    VERIFY(e.id>0 && e.path.empty() && e.image);
    int x=a.layout.view.left+48,y=a.layout.view.top+40;
    VERIFY(a.dragFiles.sweep(now())==0);
    SendMessageW(a.window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
    press(a,VK_ESCAPE,a.window);
    SendMessageW(a.window,WM_LBUTTONUP,0,MAKELPARAM(x,y));
    VERIFY(!a.expanding && !a.pressedImage && a.dragFiles.sweep(now())==0);
    a.performDrop=cancelInOle;
    drag(a.window,x,y);
    a.performDrop=receive;
    VERIFY(observed.ok && a.dragFiles.sweep(now())==0);
    loop.verifyUnchanged();
    printf("Windows DoDragDrop cancellation: no clipboard change or leftover export\n");
    observed.cancel=true;
    drag(a.window,x,y);
    VERIFY(observed.ok && observed.calls==1 && !PathFileExistsW(observed.path.c_str()));
    VERIFY(observed.path.find(join(root,L"DragCache\\"))==0);
    observed.cancel=false;observed.retain=true;
    drag(a.list,46,25);
    VERIFY(observed.ok && observed.calls==2 && PathFileExistsW(observed.path.c_str()));
    VERIFY(observed.w==1200 && observed.h==740);
    VERIFY(a.dragFiles.sweep(now())>0 && PathFileExistsW(observed.path.c_str()));
    toFolder(a,observed.path,join(root,L"接收剪贴板图片"));
    VERIFY(observed.retained && Pictures().png(Medium(observed.retained.Get(),
            CLIPFORMAT(RegisterClipboardFormatW(L"PNG"))).bytes()).width==1200);
    observed.retained.Reset();
    auto target=join(root,L"DragCache\\keep.png");
    VERIFY(CopyFileW(observed.path.c_str(),target.c_str(),TRUE));
    VERIFY(a.dragFiles.sweep(now()+31*60*Second)==0);
    VERIFY(!PathFileExistsW(observed.path.c_str()) && PathFileExistsW(target.c_str()));
    auto noLongerThere=e;
    noLongerThere.path=join(root,L"missing.png");
    observed.cancel=true;
    a.dragOut(noLongerThere);
    VERIFY(observed.ok && observed.calls==3 && !PathFileExistsW(observed.path.c_str()));
    noLongerThere.id=0;
    a.dragOut(noLongerThere);
    VERIFY(observed.calls==3 && a.noticeColor==ink::red);
    loop.verifyUnchanged();
    a.notice.clear();
    printf("Clipboard-only drag: original PNG/DIB, delayed read, cancellation, expiry and missing-path fallback OK\n");
}
} // namespace drag_tests
