namespace stream_tests {
// On a private noninteractive desktop IsWindowVisible is false even when
// WS_VISIBLE is set on the native window and every parent up to the desktop.
static bool boardVisible(HWND child) {
    return (GetWindowLongW(child,GWL_STYLE)&WS_VISIBLE) && (GetWindowLongW(GetParent(child),GWL_STYLE)&WS_VISIBLE);
}
static LPARAM center(RECT r){return MAKELPARAM((r.left+r.right)/2,(r.top+r.bottom)/2);}
static void click(App& a,int index,Part part) {
    auto slot=a.partBox(index,part);
    auto p=center(slot);
    VERIFY(a.onBoard() && boardVisible(a.feed));
    VERIFY((a.streamHit({GET_X_LPARAM(p),GET_Y_LPARAM(p)})==Hit{index,part}));
    SendMessageW(a.feed,WM_MOUSEMOVE,0,p);
    SendMessageW(a.feed,WM_LBUTTONDOWN,MK_LBUTTON,p);
    SendMessageW(a.feed,WM_LBUTTONUP,0,p);
    pump(a,60);
}
static void mixed(App& a) {
    VERIFY(boardVisible(a.feed) && !boardVisible(a.list) && !boardVisible(a.body));
    VERIFY(a.stream.snippets.size()==6 && a.stream.offsets.size()==12);
    VERIFY(a.stream.snippets.at(1).more);
    {
        drag_tests::FakeLoop loop(a);
        drag_tests::drag(a.feed,68,39);
        VERIFY(drag_tests::observed.calls==1 && drag_tests::observed.ok && !a.expanding);
        loop.verifyUnchanged();
    }
    a.dismissStatus();
    click(a,0,Part::Content);
    waitImage(a);
    VERIFY(a.expanding && !boardVisible(a.feed) && a.preview->originalWidth==1200);
    press(a,VK_ESCAPE,a.window);
    VERIFY(!a.expanding && a.onBoard() && a.stream.y==0 && !a.preview);
    press(a,VK_DOWN,a.feed);
    VERIFY(a.selected() && !a.selected()->image && a.selected()->star);
    press(a,VK_UP,a.feed);
    VERIFY(a.selected() && a.selected()->image);
}
static void texts(App& a) {
    VERIFY(a.onBoard() && a.filtered.size()==6 && !boardVisible(a.list));
    VERIFY(a.cache.empty() && a.requested.empty() && !a.preview);
    VERIFY(a.selected() && !a.selected()->image && a.selected()->star);
    VERIFY(a.stream.snippets.at(0).count==3 && a.stream.snippets.at(0).more);
    VERIFY(width(a.stream.row(0))==a.layout.w);
    render(a,L"text");
    click(a,0,Part::Read);
    VERIFY(a.reading() && !boardVisible(a.feed) && boardVisible(a.body));
    VERIFY(contains(windowText(a.body),L"图书馆二楼") && contains(windowText(a.body),L"读书会"));
    render(a,L"reading");
    press(a,VK_ESCAPE,a.body);
    auto& s=a.stream;
    VERIFY(!a.expanding && a.current==0 && s.y==0 && !GetWindowTextLengthW(a.body));
    auto id=a.entries[a.filtered.at(2)].key();
    click(a,2,Part::Copy);
    VERIFY(s.done==id && a.selected()->key()==id && a.visible && !a.copying);
    {
        ClipLock clip(a.window);
        VERIFY(clip.acquired);
        GlobalView value(CF_UNICODETEXT);
        VERIFY(value.bytes && wstring(reinterpret_cast<const wchar_t*>(value.bytes))==a.selected()->text);
    }
    render(a,L"copied");
    SendMessageW(a.feed,WM_MOUSELEAVE,0,0);
    a.onTimer(CopyFeedback);
    VERIFY(s.done.empty());
    resize(a,408,510);
    a.select(0);
    render(a,L"text-narrow");
    auto initial=GetClipboardSequenceNumber();
    VERIFY(s.snippets.at(1).count==1);
    // A search term can be split across two lines by narrow window wrapping.
    auto& wrapped=s.snippets.at(2);
    auto& original=a.entries[a.filtered[2]].text;
    VERIFY(wrapped.count==2 && wrapped.lines[1].start>1);
    auto term=original.substr(wrapped.lines[1].start-1,2);
    auto left=highlightSpan(original,term,wrapped.lines[0]);
    auto right=highlightSpan(original,term,wrapped.lines[1]);
    VERIFY(left.length==1 && left.start==wrapped.lines[0].length-1);
    VERIFY(right.length==1 && right.start==0);
    VERIFY(!highlightSpan(original,L"…",wrapped.lines[1]).length);
    // Fine wheel movement can leave the pointer over the same action.
    // Releasing the mouse must still not copy the item.
    auto pending=center(a.partBox(1,Part::Copy));
    SendMessageW(a.feed,WM_LBUTTONDOWN,MK_LBUTTON,pending);
    SendMessageW(a.feed,WM_MOUSEWHEEL,MAKEWPARAM(MK_LBUTTON,-8),pending);
    SendMessageW(a.feed,WM_LBUTTONUP,0,pending);
    VERIFY(!GetCapture() && s.done.empty() && GetClipboardSequenceNumber()==initial);
    a.scrollStream(0);
    auto pressed=center(a.partBox(2,Part::Copy));
    SendMessageW(a.feed,WM_LBUTTONDOWN,MK_LBUTTON,pressed);
    SendMessageW(a.feed,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(GET_X_LPARAM(pressed),GET_Y_LPARAM(pressed)-93));
    SendMessageW(a.feed,WM_LBUTTONUP,0,pressed);
    VERIFY(s.y==93 && GetClipboardSequenceNumber()==initial && s.done.empty());
    render(a,L"scrolled");
    auto thumb=center(a.streamTrack(true));
    SendMessageW(a.feed,WM_LBUTTONDOWN,MK_LBUTTON,thumb);
    SendMessageW(a.feed,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(GET_X_LPARAM(thumb),s.h+300));
    SendMessageW(a.feed,WM_LBUTTONUP,0,thumb);
    VERIFY(s.y==s.maxY() && s.maxY()>0);
    resize(a,1326,861,144);
    a.select(0);
    render(a,L"text-hidpi");
    resize(a,884,574);
    a.select(0);
    SetFocus(a.search);
    printf("Full-width clipboard: text lines, full reader, direct copy, drag scroll, scrollbar and DPI OK\n");
}
static void clipboardImage(App& a) {
    drag_tests::FakeLoop loop(a);
    drag_tests::observed.cancel=true;
    drag_tests::drag(a.feed,46,35);
    VERIFY(drag_tests::observed.calls==1 && drag_tests::observed.ok && !PathFileExistsW(drag_tests::observed.path.c_str()));
    loop.verifyUnchanged();
}
// Only respond to this test process's modal dialog on the private desktop.
static HWND dialogOwner=nullptr;
static int choice=0;
static bool answered=false;
static BOOL CALLBACK findDialog(HWND candidate,LPARAM) {
    wchar_t name[64]{};
    if(GetWindow(candidate,GW_OWNER)!=dialogOwner ||
       GetWindowThreadProcessId(candidate,nullptr)!=GetCurrentThreadId() ||
       !GetClassNameW(candidate,name,64) || wcscmp(name,L"#32770")!=0) return TRUE;
    HWND b=GetDlgItem(candidate,choice);
    if(!b)return TRUE;
    answered=PostMessageW(candidate,WM_COMMAND,MAKEWPARAM(choice,BN_CLICKED),LPARAM(b))!=FALSE;
    return FALSE;
}
static void CALLBACK respond(HWND,UINT,UINT_PTR,DWORD){
    if(!answered)EnumThreadWindows(GetCurrentThreadId(),findDialog,0);
}
static void remove(App& a,int index,int response) {
    choice=response;answered=false;dialogOwner=a.window;
    auto timer=SetTimer(nullptr,0,25,respond);
    VERIFY(timer);
    click(a,index,Part::Remove);
    KillTimer(nullptr,timer);dialogOwner=nullptr;
    VERIFY(answered);
}
static void mutations(App& a,HWND other) {
    button(a,Texts);
    auto n=a.filtered.size();
    VERIFY(n>25 && a.stream.maxY()>0);
    auto& s=a.stream;
    a.scrollStream(s.offsets[7]+13);
    auto first=a.entries[a.filtered.at(s.first())].key();
    int initial=s.y;
    auto row=s.first()+2;
    auto item=a.entries[a.filtered.at(row)].key();
    auto pressed=center(a.partBox(row,Part::Remove));
    SendMessageW(a.feed,WM_LBUTTONDOWN,MK_LBUTTON,pressed);
    VERIFY(s.press.part==Part::Remove);
    Clipboard sender;Outgoing next;
    next.text=L"  第一行保留空格\r\n第二行 & 书签\r\n第三行 😃\r\n第四行 · 收尾测试  ";
    VERIFY(sender.publish(other,next));
    pump(a,5000,[&]{return a.filtered.size()==n+1 && !a.loading;});
    VERIFY(a.entries[a.filtered.at(s.first())].key()==first && s.y-s.offsets[s.first()]==13);
    VERIFY(s.y>initial && s.press.part==Part::None);
    SendMessageW(a.feed,WM_LBUTTONUP,0,pressed);
    VERIFY(a.filtered.size()==n+1 && a.entries[a.filtered.at(row+1)].key()==item);
    int stayed=s.y;
    DWORD clip=GetClipboardSequenceNumber();
    remove(a,row+1,IDCANCEL);
    VERIFY(a.filtered.size()==n+1 && s.y==stayed && a.selected()->key()==item);
    remove(a,row+1,IDOK);
    pump(a,5000,[&]{return a.filtered.size()==n && !a.loading;});
    for(auto idx:a.filtered) VERIFY(a.entries[idx].key()!=item);
    VERIFY(s.y==stayed && GetClipboardSequenceNumber()==clip);
    VERIFY(a.entries[a.filtered.at(s.first())].key()==first);
    press(a,VK_HOME,a.feed);
    VERIFY(s.y==0 && a.current==0 && a.selected()->text==next.text);
    click(a,0,Part::Copy);
    {
        ClipLock lock(a.window);
        VERIFY(lock.acquired);
        GlobalView data(CF_UNICODETEXT);
        VERIFY(data.bytes && wstring(reinterpret_cast<const wchar_t*>(data.bytes))==next.text);
    }
    click(a,1,Part::Copy);
    click(a,2,Part::Copy);
    VERIFY(s.done==a.selected()->key() && a.current==2 && a.visible && !a.copying);
    {
        ClipLock lock(a.window);
        VERIFY(lock.acquired);
        GlobalView data(CF_UNICODETEXT);
        VERIFY(data.bytes && wstring(reinterpret_cast<const wchar_t*>(data.bytes))==a.selected()->text);
    }
    press(a,VK_SPACE,a.feed);
    VERIFY(a.reading() && GetFocus()==a.body);
    press(a,VK_ESCAPE,a.body);
    VERIFY(a.onBoard() && a.current==2 && s.y==0);
    auto initialTime=GetTickCount64();
    pump(a,2000,[&]{return s.done.empty();});
    VERIFY(GetTickCount64()-initialTime<1900);
    SetWindowTextW(a.search,L"收尾测试");
    pump(a,1000,[&]{return a.filtered.size()==1;});
    auto match=s.snippets.at(0);
    VERIFY(a.selected()->text==next.text && match.prefix);
    VERIFY(contains(next.text.substr(match.lines[0].start,match.lines[0].length),L"收尾测试"));
    render(a,L"deep-search");
    click(a,0,Part::Read);
    DWORD left=0,right=0;
    SendMessageW(a.body,EM_GETSEL,WPARAM(&left),LPARAM(&right));
    VERIFY(a.reading() && windowText(a.body).substr(left,right-left)==L"收尾测试");
    press(a,VK_ESCAPE,a.body);
    press(a,VK_ESCAPE,a.search);
    VERIFY(a.filtered.size()==n);
    auto stale=center(a.partBox(2,Part::Copy));
    SendMessageW(a.feed,WM_LBUTTONDOWN,MK_LBUTTON,stale);
    press(a,VK_ESCAPE,a.feed);
    SendMessageW(a.feed,WM_LBUTTONUP,0,stale);
    VERIFY(s.done.empty() && a.visible && !GetCapture());
    press(a,VK_END,a.feed);
    VERIFY(a.current==int(n-1) && s.y==s.maxY());
    press(a,VK_PRIOR,a.feed);
    VERIFY(a.current<int(n-1) && s.y<s.maxY());
    dismiss(a);
    VERIFY(a.entries.empty() && s.snippets.empty() && s.offsets.empty());
    expose(a);
    pump(a,5000,[&]{return a.listed && !a.loading;});
    VERIFY(a.tab==2 && a.current==0 && a.stream.y==0 && a.filtered.size()==n && a.query.empty());
    SetFocus(a.buttons[Favorites]);
    press(a,VK_TAB,a.buttons[Favorites]);
    VERIFY(GetFocus()==a.feed);
    press(a,VK_SPACE,a.feed);
    VERIFY(a.reading() && GetFocus()==a.body);
    SendMessageW(a.window,WM_MOUSEWHEEL,MAKEWPARAM(0,-WHEEL_DELTA),0);
    press(a,VK_ESCAPE,a.body);
    VERIFY(a.onBoard() && a.visible && a.tab==2);
    next.text=wstring(36000,L'例')+L"\r\n这里是长文的最后一行 · 检索终点";
    VERIFY(sender.publish(other,next));
    pump(a,5000,[&]{return a.filtered.size()==n+1 && a.selected()->text==next.text;});
    SetWindowTextW(a.search,L"检索终点");
    pump(a,1000,[&]{return a.filtered.size()==1;});
    click(a,0,Part::Read);
    SendMessageW(a.body,EM_GETSEL,WPARAM(&left),LPARAM(&right));
    printf("Long match: selection %lu .. %lu, edit length %d, first visible %lld / %lld lines\n",
        left,right,GetWindowTextLengthW(a.body),SendMessageW(a.body,EM_GETFIRSTVISIBLELINE,0,0),
        SendMessageW(a.body,EM_GETLINECOUNT,0,0));
    VERIFY(left>36000 && right-left==4 && SendMessageW(a.body,EM_GETFIRSTVISIBLELINE,0,0)>0);
    RECT textArea{};
    SendMessageW(a.body,EM_GETRECT,0,LPARAM(&textArea));
    auto matchAt=SendMessageW(a.body,EM_POSFROMCHAR,left,0);
    VERIFY(matchAt!=-1 && PtInRect(&textArea,POINT{GET_X_LPARAM(matchAt),GET_Y_LPARAM(matchAt)}));
    render(a,L"long-match");
    press(a,VK_ESCAPE,a.body);
    press(a,VK_ESCAPE,a.search);
    SetFocus(a.search);
    press(a,VK_SPACE,a.search);
    VERIFY(a.reading());
    press(a,VK_ESCAPE,a.body);
    printf("Keyboard preview, tab restoration and deep search in 36,000-character text OK\n");
    printf("Text actions: safe refresh, cancel/delete, exact multiline copy, fast reuse, feedback reset and paging OK\n");
}
static void many(App& a) {
    LARGE_INTEGER frequency{},start{},ready{},end{};
    VERIFY(QueryPerformanceFrequency(&frequency) && QueryPerformanceCounter(&start));
    a.switchTab(2);
    VERIFY(a.filtered.size()==200 && a.onBoard() && a.stream.snippets.size()==200);
    QueryPerformanceCounter(&ready);
    int children=0;
    for(auto child=GetWindow(a.window,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))++children;
    VERIFY(children<25);
    auto before=UsageSample();
    HDC ref=GetDC(a.feed);
    HDC dc=CreateCompatibleDC(ref);
    HBITMAP bmp=CreateCompatibleBitmap(ref,a.stream.w,a.stream.h);
    VERIFY(ref && dc && bmp);
    auto previous=SelectObject(dc,bmp);
    for(int i=0;i<240;++i) {
        int direction=i<120?-1:1;
        SendMessageW(a.feed,WM_MOUSEWHEEL,MAKEWPARAM(0,direction*WHEEL_DELTA),0);
        if(i%8==0)SendMessageW(a.feed,WM_PRINTCLIENT,WPARAM(dc),PRF_CLIENT);
        if(i==119)VERIFY(a.stream.first()>80);
    }
    VERIFY(a.stream.y==0);
    GdiFlush();
    SelectObject(dc,previous);DeleteObject(bmp);DeleteDC(dc);ReleaseDC(a.feed,ref);
    QueryPerformanceCounter(&end);
    auto after=UsageSample();
    VERIFY(after.gdi<=before.gdi+3 && after.user<=before.user+3);
    printf("200 text clips, %d child controls: layout %.2f ms; 240 wheel events with 30 renders %.2f ms\n",
            children,(ready.QuadPart-start.QuadPart)*1000.0/frequency.QuadPart,
            (end.QuadPart-ready.QuadPart)*1000.0/frequency.QuadPart);
    after.print("Text board after 240 wheel events");
}
} // namespace stream_tests
