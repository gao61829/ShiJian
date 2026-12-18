#pragma once
namespace sj {
// The display only contains spans into the original text. Copy always uses the
// original record, including line breaks, significant spaces and offscreen text.
inline Snippet fitSnippet(HDC dc,const wstring& text,int available,int pos=0) {
    Snippet out;
    const int end=int(text.size());
    out.prefix=pos>0;
    auto skip=[&]{while(pos<end && (text[pos]<=L' ' || text[pos]==0x3000)) ++pos;};
    skip();
    while(pos<end && out.count<int(out.lines.size())) {
        int until=pos;
        while(until<end && until-pos<1024 && text[until]!=L'\n' && text[until]!=L'\r') ++until;
        SIZE measured{};int fit=0;
        int spanWidth=available-(out.prefix && out.count==0?measure(dc,L"…",HFONT(GetCurrentObject(dc,OBJ_FONT))):0);
        GetTextExtentExPointW(dc,text.data()+pos,until-pos,spanWidth,&fit,nullptr,&measured);
        fit=bound(fit,1,until-pos);
        int next=pos+fit;
        if(next<until && !iswspace(text[next])) {
            // Keep ordinary Latin words together, but allow a long unbroken URL to wrap.
            int word=next;
            while(word>pos && text[word-1]<128 && !iswspace(text[word-1]) &&
                  !wcschr(L"/\\-?&=",text[word-1])) --word;
            if(next-word<26 && word>pos+fit/2 && word<next && text[next]<128) next=word;
        }
        if(next<end && IS_HIGH_SURROGATE(text[next-1]) && IS_LOW_SURROGATE(text[next])) {
            if(next==pos+1) ++next;else --next;
        }
        int last=next;
        while(last>pos && text[last-1]<=L' ') --last;
        out.lines[out.count++]={pos,last-pos};
        pos=next;skip();
    }
    out.more=pos<end;
    return out;
}
// Search the original text, including enough context for a result that
// straddles a soft wrap. Generated ellipses are never part of a match.
inline Snippet::Line highlightSpan(const wstring& text,const wstring& query,Snippet::Line line) {
    if(query.empty() || !line.length)return {};
    int extra=int(query.size())-1;
    int from=std::max(0,line.start-extra);
    int end=line.start+line.length;
    int until=std::min(int(text.size()),end+extra);
    int pos=FindStringOrdinal(FIND_FROMSTART,text.data()+from,until-from,query.data(),int(query.size()),TRUE);
    if(pos<0)return {};
    int left=std::max(line.start,from+pos);
    int right=std::min(end,from+pos+int(query.size()));
    return {left-line.start,right-left};
}
inline wstring clockLabel(Int stamp) {
    auto t=localTime(stamp),today=localTime(now());
    wchar_t value[48]{};
    if(t.wYear!=today.wYear) swprintf(value,48,L"%04u/%02u/%02u  %02u:%02u",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute);
    else if(t.wMonth!=today.wMonth || t.wDay!=today.wDay)
        swprintf(value,48,L"%02u/%02u  %02u:%02u",t.wMonth,t.wDay,t.wHour,t.wMinute);
    else swprintf(value,48,L"%02u:%02u",t.wHour,t.wMinute);
    return value;
}
inline void App::measureStream(bool rebuild) {
    auto& s=stream;
    if(!feed || tab==1 || layout.w<1) return;
    int top=s.first();
    const int insetY=s.offsets.empty()?0:s.y-s.offsets[top];
    s.h=std::max(1,layout.h-navHeight());
    s.w=layout.w;
    if(rebuild || s.measuredWidth!=s.w || s.offsets.size()!=filtered.size()+1) {
        s.measuredWidth=s.w;
        s.offsets.clear();s.offsets.reserve(filtered.size()+1);
        s.snippets.clear();s.offsets.push_back(0);
        auto dc=GetDC(feed);
        auto old=SelectObject(dc,fonts.text);
        TEXTMETRICW metrics{};GetTextMetricsW(dc,&metrics);
        s.line=std::max(px(23),int(metrics.tmHeight)+px(2));
        for(int i=0;i<int(filtered.size());++i) {
            const auto& e=entries[filtered[i]];
            int rowHeight=px(106);
            if(!e.image) {
                const int available=std::max(px(50),s.w-px(s.w<px(560)?136:197));
                auto lines=fitSnippet(dc,e.text,available);
                if(!query.empty() && lines.more && lines.count) {
                    const auto& last=lines.lines[lines.count-1];
                    int found=FindStringOrdinal(FIND_FROMSTART,e.text.data(),int(e.text.size()),query.data(),int(query.size()),TRUE);
                    if(found>=0 && found+int(query.size())>last.start+last.length) {
                        int start=found;
                        while(start>0 && found-start<10 && e.text[start-1]!=L'\n' && e.text[start-1]!=L'\r')--start;
                        if(start>0 && IS_LOW_SURROGATE(e.text[start]))--start;
                        lines=fitSnippet(dc,e.text,available,start);
                    }
                }
                rowHeight=px(55)+std::max(1,lines.count)*s.line;
                s.snippets.emplace(i,lines);
            }
            s.offsets.push_back(s.offsets.back()+rowHeight);
        }
        SelectObject(dc,old);ReleaseDC(feed,dc);
        if(top<int(filtered.size())) s.y=s.offsets[top]+std::min(insetY,s.offsets[top+1]-s.offsets[top]-1);
    }
    s.y=bound(s.y,0,s.maxY());
}
inline RECT App::streamTrack(bool thumb)const {
    auto& s=stream;
    if(!s.maxY() || s.h<px(48)) return {};
    RECT track=rect(s.w-px(14),px(5),px(14),s.h-px(10));
    if(!thumb)return track;
    int size=bound(MulDiv(height(track),s.h,s.offsets.back()),px(34),height(track));
    return rect(track.left,track.top+MulDiv(height(track)-size,s.y,s.maxY()),width(track),size);
}
inline RECT App::partBox(int i,Part part)const {
    const auto& s=stream;
    RECT row=s.row(i);
    int y=(row.top+row.bottom-px(38))/2;
    const bool small=s.w<px(560);
    const int x=s.w-px(small?55:62);
    switch(part) {
        case Part::Copy:return rect(x,y,px(38),px(38));
        case Part::Remove:return rect(x-px(small?42:49),y,px(36),px(38));
        case Part::Favorite:{
            auto sn=s.snippets.find(i);
            if(small && sn!=s.snippets.end()){
                auto read=partBox(i,Part::Read);
                return rect(read.left+px((sn->second.more||sn->second.prefix)?49:-5),read.top,px(33),height(read));
            }
            return rect(x-px(small?81:89),y,px(36),px(38));
        }
        case Part::Read:{
            auto t=localTime(entries[filtered[i]].stamp),today=localTime(now());
            int offset=t.wYear!=today.wYear?130:(t.wMonth!=today.wMonth||t.wDay!=today.wDay)?95:49;
            return rect(px((small?20:29)+offset),row.bottom-px(40),px(48),px(31));
        }
        default:return row;
    }
}
inline Hit App::streamHit(POINT point) const {
    const auto& s=stream;
    if(!onBoard() || filtered.empty() || point.x<0 || point.x>=s.w || point.y<0 || point.y>=s.h) return {};
    auto track=streamTrack(false),thumb=streamTrack(true);
    if(PtInRect(&track,point))return {-1,PtInRect(&thumb,point)?Part::Thumb:Part::Track};
    int i=s.at(s.y+point.y);
    if(i<0 || i>=int(filtered.size()))return {};
    for(auto part:{Part::Copy,Part::Remove,Part::Favorite,Part::Read}) {
        if(part==Part::Favorite && !entries[filtered[i]].star && i!=current && i!=s.hover.index) continue;
        if(part==Part::Read) {
            auto sn=s.snippets.find(i);
            if(sn==s.snippets.end() || (!sn->second.more && !sn->second.prefix))continue;
        }
        auto area=partBox(i,part);
        if(PtInRect(&area,point)) return {i,part};
    }
    return {i,Part::Content};
}
inline void App::streamHover(Hit hit) {
    if(stream.hover==hit) return;
    auto prev=stream.hover;
    stream.hover=hit;
    if(tip) {
        TOOLINFOW tool{};tool.cbSize=sizeof(tool);tool.hwnd=feed;tool.uId=1;
        SendMessageW(tip,TTM_DELTOOLW,0,reinterpret_cast<LPARAM>(&tool));
        const wchar_t* hint=nullptr;
        if(hit.index>=0 && hit.index<int(filtered.size())) {
            const auto& e=entries[filtered[hit.index]];
            if(hit.part==Part::Copy) hint=e.image?L"复制图片":L"复制全文";
            if(hit.part==Part::Remove) hint=e.id?L"删除记录":L"隐藏截图";
            if(hit.part==Part::Favorite) hint=e.star?L"取消收藏":L"收藏";
            if(hit.part==Part::Read) hint=L"查看全文";
            if(hint) {
                tool.uFlags=TTF_SUBCLASS;
                tool.rect=partBox(hit.index,hit.part);
                tool.lpszText=const_cast<wchar_t*>(hint);
                SendMessageW(tip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool));
            }
        }
    }
    for(auto row:{prev.index,hit.index}) if(row>=0 && row+1<int(stream.offsets.size())) {
        auto area=stream.row(row);InvalidateRect(feed,&area,FALSE);
    }
    if(prev.index<0 || hit.index<0) invalidate(Feed);
}
inline void App::scrollStream(int y,bool follow) {
    auto& s=stream;
    int target=bound(y,0,s.maxY());
    if(s.y==target)return;
    s.y=target;
    streamHover({});
    if(follow && !pressedImage && current>=0 && current+1<int(s.offsets.size())) {
        auto r=s.row(current);
        if(r.bottom<=0 || r.top>=s.h) {
            int next=s.first();
            if(r.top>=s.h)next=std::max(next,s.at(s.y+s.h-1));
            else if(s.row(next).bottom<px(35) && next+1<int(filtered.size())) ++next;
            select(next,false,false);
        }
    }
    invalidate(Feed);
    if(tab!=2)delay(ThumbDelay,22);
}
inline void App::revealRow(int i) {
    auto& s=stream;
    if(!onBoard() || i<0 || i+1>=int(s.offsets.size()))return;
    const auto r=s.row(i);
    if(r.top<0)scrollStream(s.offsets[i],false);
    else if(r.bottom>s.h)scrollStream(s.offsets[i+1]-s.h,false);
}
inline void App::resetStreamPress() {
    auto& s=stream;
    bool release=s.press.part!=Part::None;
    s.press={};s.scrolling=false;s.pressedKey.clear();
    if(release && GetCapture()==feed)ReleaseCapture();
    if(release)invalidate(Feed);
}
inline void App::drawThumb(HDC dc,RECT box,const Entry& e) {
    auto it=cache.find(e.key());
    rounded(dc,box,px(7),ink::field);
    if(it==cache.end() || !it->second.pic) {
        label(dc,box,glyph::photo,fonts.symbol,ink::dim,DT_CENTER);
        return;
    }
    it->second.used=GetTickCount64();
    auto& p=*it->second.pic;
    auto size=fitSize(p.width,p.height,width(box),height(box));
    auto dest=middle(box,size.cx,size.cy);
    POINT origin{};GetViewportOrgEx(dc,&origin);
    auto clip=CreateRoundRectRgn(box.left+origin.x,box.top+origin.y,box.right+origin.x+1,
                                box.bottom+origin.y+1,px(13),px(13));
    int saved=SaveDC(dc);
    ExtSelectClipRgn(dc,clip,RGN_AND);DeleteObject(clip);
    blit(dc,dest,p);RestoreDC(dc,saved);
}
inline void App::drawStream(HDC dc) {
    auto& s=stream;
    auto pane=rect(0,0,s.w,s.h);
    const bool small=s.w<px(560);
    fill(dc,pane,ink::paper);
    if(changing || !onBoard() || s.offsets.size()!=filtered.size()+1) return;
    RECT dirty{};GetClipBox(dc,&dirty);
    for(int i=s.first();i<int(filtered.size());++i) {
        const RECT row=s.row(i);
        if(row.top>=s.h || row.top>=dirty.bottom) break;
        if(row.bottom<=dirty.top)continue;
        const auto& e=entries[filtered[i]];
        const bool selectedRow=i==current;
        const bool hot=s.hover.index==i;
        const bool copied=!s.done.empty() && e.key()==s.done;
        auto cell=inset(row,px(small?9:12),px(4));
        if(selectedRow || hot) {
            rounded(dc,cell,px(11),selectedRow?ink::selected:ink::panel);
        } else if(i && i-1!=current && i-1!=s.hover.index) {
            int insetX=px(small?20:29);
            fill(dc,rect(insetX,row.top,s.w-2*insetX,1),ink::rule);
        }
        int x=px(small?20:29);
        int limit=s.w-px(small?(e.image?140:105):159);
        int metadata=row.bottom-px(35);
        bool more=false;
        if(e.image) {
            RECT thumb=rect(x,row.top+px(small?23:14),px(small?87:126),px(small?60:78));
            drawThumb(dc,thumb,e);
            x=thumb.right+px(small?11:18);
            label(dc,rect(x,row.top+px(25),limit-x,px(27)),e.title(),fonts.text,ink::dark);
            metadata=row.top+px(58);
        } else {
            auto it=s.snippets.find(i);
            if(it==s.snippets.end())continue;
            const auto& sn=it->second;
            more=sn.more || sn.prefix;
            if(!sn.count) label(dc,rect(x,row.top+px(14),limit-x,s.line),
                  e.damaged?L"无法解密此条文字":L"空白文字",fonts.normal,e.damaged?ink::red:ink::muted);
            for(int j=0;j<sn.count;++j) {
                const auto span=sn.lines[j];
                auto str=e.text.substr(span.start,span.length);
                std::replace(str.begin(),str.end(),L'\t',L' ');
                if(j==0 && sn.prefix)str.insert(0,L"…");
                if(sn.more && j+1==sn.count && !str.empty() && !wcschr(L"。？！…；",str.back())) str+=L"…";
                auto line=rect(x,row.top+px(14)+j*s.line,limit-x,s.line);
                auto match=highlightSpan(e.text,query,span);
                if(match.length>0) {
                    int pos=match.start+int(j==0 && sn.prefix);
                    int left=measure(dc,str.substr(0,pos),fonts.text);
                    int right=measure(dc,str.substr(0,pos+match.length),fonts.text);
                    auto mark=rect(x+left-px(1),line.top+px(1),std::min(right,limit-x)-left+px(2),s.line-px(2));
                    rounded(dc,mark,px(4),RGB(184,233,221));
                }
                label(dc,line,str,fonts.text,ink::dark);
            }
        }
        wstring time=clockLabel(e.stamp);
        if(e.image && (!small || time.size()==5)) time+=L"    ·    "+formatSize(e.size);
        label(dc,rect(x,metadata,limit-x,px(21)),time,fonts.key,ink::soft);
        if(more) {
            auto open=partBox(i,Part::Read);
            const bool over=s.hover==Hit{i,Part::Read};
            label(dc,rect(open.left,open.top,px(30),height(open)),L"全文",fonts.small,over?ink::strong:ink::accent);
            label(dc,rect(open.left+px(26),open.top,px(17),height(open)),glyph::forward,fonts.mini,ink::accent,DT_CENTER);
        }
        for(auto part:{Part::Favorite,Part::Remove,Part::Copy}) {
            const Hit hit{i,part};
            const auto slot=partBox(i,part);
            bool over=s.hover==hit,pressed=s.press==hit && over;
            RECT bg=middle(slot,px(35),px(35));
            if(part==Part::Copy) {
                const bool busy=copying && e.key()==copyKey;
                auto color=e.damaged?ink::dim:copied || pressed?ink::paper:ink::accent;
                if(!e.damaged)rounded(dc,bg,px(9),copied || pressed?ink::accent:over || selectedRow?ink::focus:ink::mint);
                label(dc,slot,copied?glyph::ok:busy?glyph::more:glyph::copy,fonts.symbol,color,DT_CENTER);
            } else if(part==Part::Remove) {
                if(over)rounded(dc,bg,px(8),ink::blush);
                label(dc,slot,glyph::trash,fonts.symbol,over?ink::red:ink::faint,DT_CENTER);
            } else if(e.star || hot || selectedRow) {
                const bool inlineStar=small && !e.image;
                if(over)rounded(dc,inlineStar?middle(slot,px(26),px(26)):bg,px(8),ink::focus);
                label(dc,slot,e.star?glyph::starOn:glyph::star,inlineStar?fonts.mini:fonts.symbol,e.star||over?ink::accent:ink::faint,DT_CENTER);
            }
        }
    }
    if(s.maxY()) {
        const bool hover=s.hover.part==Part::Track || s.hover.part==Part::Thumb || s.press.part==Part::Thumb;
        auto thumb=streamTrack(true);
        if(height(thumb)>0)rounded(dc,middle(thumb,px(hover?7:4),height(thumb)),px(4),hover?ink::dim:ink::border);
    }
    drawNotice(dc,pane);
}
inline std::optional<LRESULT> App::streamEvent(UINT m,WPARAM w,LPARAM l) {
    auto& s=stream;
    if(pointerEvent(feed,m,w,l))return 0;
    const POINT pt{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
    switch(m) {
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:{
            PAINTSTRUCT ps{};
            HDC dc=BeginPaint(feed,&ps);
            if(width(ps.rcPaint)>0 && height(ps.rcPaint)>0) {
                PaintBuffer buffer(dc,ps.rcPaint);
                drawStream(buffer.dc);
            }
            EndPaint(feed,&ps);return 0;
        }
        case WM_PRINTCLIENT:drawStream(HDC(w));return 0;
        case WM_MOUSEWHEEL:{
            if(s.press.part!=Part::None)resetStreamPress();
            UINT lines=3;
            SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);
            int amount=lines==WHEEL_PAGESCROLL?s.h-px(26):int(std::min(100u,lines))*px(26);
            s.wheel-=GET_WHEEL_DELTA_WPARAM(w)*amount;
            scrollStream(s.y+s.wheel/WHEEL_DELTA);
            s.wheel%=WHEEL_DELTA;
            return 0;
        }
        case WM_GESTURE:{
            GESTUREINFO g{};g.cbSize=sizeof(g);
            auto handle=reinterpret_cast<HGESTUREINFO>(l);
            if(!GetGestureInfo(handle,&g) || g.dwID!=GID_PAN)break;
            CloseGestureInfoHandle(handle);
            if(g.dwFlags&GF_BEGIN){resetStreamPress();resetPress();}
            else scrollStream(s.y+s.touchY-g.ptsLocation.y);
            s.touchY=g.ptsLocation.y;
            return 0;
        }
        case WM_LBUTTONDBLCLK:case WM_LBUTTONDOWN:{
            if(!visible || !onBoard() || changing || transferring)return 0;
            auto hit=streamHit(pt);
            SetFocus(feed);
            if(hit.part==Part::Track) {
                scrollStream(s.y+(pt.y<streamTrack(true).top?-1:1)*(s.h-px(28)));
                return 0;
            }
            if(hit.index<0 && hit.part!=Part::Thumb)return 0;
            if(hit.index>=0) {
                const auto& e=entries[filtered[hit.index]];
                if(m==WM_LBUTTONDBLCLK) {
                    if(hit.part==Part::Content) {select(hit.index,false,false);copy(true);}
                    return 0;
                }
                if(e.image && hit.part==Part::Content) {
                    select(hit.index,false,false);
                    if(selected())armImage(feed,pt,*selected());
                    return 0;
                }
                s.pressedKey=e.key();
            }
            s.down=pt;s.press=hit;s.origin=s.y;s.scrolling=false;
            SetCapture(feed);
            if(GetCapture()!=feed)resetStreamPress();
            streamHover(hit);invalidate(Feed);return 0;
        }
        case WM_MOUSEMOVE:{
            TRACKMOUSEEVENT event{sizeof(event),TME_LEAVE,feed,0};
            TrackMouseEvent(&event);
            if(s.press.part!=Part::None) {
                if(!(w&MK_LBUTTON))resetStreamPress();
                else {
                    int diff=int(pt.y-s.down.y);
                    if(s.press.part==Part::Thumb) {
                        int room=height(streamTrack(false))-height(streamTrack(true));
                        if(room>0)scrollStream(s.origin+MulDiv(diff,s.maxY(),room));
                        return 0;
                    }
                    if(std::abs(diff)>std::max(3,GetSystemMetrics(SM_CYDRAG)))s.scrolling=true;
                    if(s.scrolling){scrollStream(s.origin-diff);return 0;}
                }
            }
            streamHover(streamHit(pt));return 0;
        }
        case WM_LBUTTONUP:{
            auto hit=streamHit(pt);
            bool clicked=!s.scrolling && hit.index>=0 && s.press==hit &&
                         entries[filtered[hit.index]].key()==s.pressedKey;
            resetStreamPress();
            if(!clicked)return 0;
            select(hit.index,false,false);
            switch(hit.part) {
                case Part::Copy:copy(false);break;
                case Part::Remove:removeItem();break;
                case Part::Favorite:toggleStar();break;
                case Part::Read:expanded(true);break;
                default:break;
            }
            return 0;
        }
        case WM_MOUSELEAVE:streamHover({});return 0;
        case WM_CAPTURECHANGED:case WM_CANCELMODE:case WM_RBUTTONDOWN:
            resetStreamPress();break;
        case WM_SETFOCUS:case WM_KILLFOCUS:invalidate(Feed);break;
        case WM_SETCURSOR:{
            if(LOWORD(l)!=HTCLIENT)break;
            POINT point{};GetCursorPos(&point);ScreenToClient(feed,&point);
            auto hit=streamHit(point);
            bool link=hit.index>=0 && (hit.part!=Part::Content || entries[filtered[hit.index]].image);
            SetCursor(LoadCursorW(nullptr,link?IDC_HAND:IDC_ARROW));return TRUE;
        }
        case WM_CONTEXTMENU:{
            POINT screen=pt;
            if(pt.x==-1 && pt.y==-1) {
                if(current<0)return 0;
                revealRow(current);
                screen={px(40),s.row(current).top+px(24)};ClientToScreen(feed,&screen);
            } else {
                POINT p=pt;ScreenToClient(feed,&p);
                auto hit=streamHit(p);
                if(hit.index<0)return 0;
                select(hit.index,false,false);
            }
            popup(More,screen);return 0;
        }
    }
    return std::nullopt;
}
} // namespace sj
