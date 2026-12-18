#pragma once
namespace sj {
inline void App::cleanDragFiles() {
    cancel(CleanDragFiles);
    if(exiting) return;
    UINT next=transferring?60000:dragFiles.sweep(now());
    if(next) delay(CleanDragFiles,next);
}
inline int App::imageRow(POINT point) const {
    if(!visible || changing || expanding || filtered.empty()) return -1;
    const auto hit=SendMessageW(list,LB_ITEMFROMPOINT,0,MAKELPARAM(point.x,point.y));
    const int row=int(LOWORD(hit));
    RECT r{};
    if(HIWORD(hit) || row>=int(filtered.size()) || !entries[filtered[row]].image ||
       SendMessageW(list,LB_GETITEMRECT,row,LPARAM(&r))==LB_ERR || !PtInRect(&r,point)) return -1;
    return row;
}
inline void App::armImage(HWND source,POINT point,const Entry& item) {
    if(!visible || transferring || !item.image || item.damaged) return;
    heldImage=item.reference(); // A directory or clipboard refresh can reorder the list while pressed.
    pressPoint=point;
    pressedImage=source;
    SetCapture(source);
    if(GetCapture()!=source) resetPress();
}
inline void App::resetPress() {
    HWND captured=pressedImage;
    pressedImage=nullptr;
    heldImage=Entry{};
    if(captured && GetCapture()==captured) ReleaseCapture();
}
inline bool App::pointerEvent(HWND source,UINT message,WPARAM keys,LPARAM coords) {
    if(!pressedImage || source!=pressedImage) return false;
    if(message==WM_CAPTURECHANGED || message==WM_CANCELMODE || message==WM_RBUTTONDOWN ||
       message==WM_MBUTTONDOWN || message==WM_DESTROY) {
        resetPress();return false;
    }
    if(message!=WM_MOUSEMOVE && message!=WM_LBUTTONUP) return false;
    POINT p{GET_X_LPARAM(coords),GET_Y_LPARAM(coords)};
    const bool moved=std::abs(p.x-pressPoint.x)>=std::max(2,GetSystemMetrics(SM_CXDRAG)) ||
                     std::abs(p.y-pressPoint.y)>=std::max(2,GetSystemMetrics(SM_CYDRAG));
    if(message==WM_LBUTTONUP || !(keys&MK_LBUTTON)) {
        const bool open=message==WM_LBUTTONUP && !moved && !expanding && selected() &&
                        selected()->key()==heldImage.key() &&
                        ((source==window && PtInRect(&layout.view,p) && preview) ||
                         (source==feed && streamHit(p)==Hit{current,Part::Content}));
        resetPress();
        if(open) expanded(true);
    } else if(moved) {
        auto item=move(heldImage);
        resetPress(); // Hand mouse capture to the OLE drag loop.
        dragOut(move(item));
    }
    return true;
}

// A small copy of an already displayed preview follows the pointer. There is no
// thumbnail decoding on this path and a missing thumbnail never blocks a drag.
inline void attachDragImage(IDataObject* data,const Picture& pic,int size) {
    if(!pic.width || !pic.height || pic.pixels.empty()) return;
    ComPtr<IDragSourceHelper> helper;
    if(FAILED(CoCreateInstance(CLSID_DragDropHelper,nullptr,CLSCTX_INPROC_SERVER,
             IID_IDragSourceHelper,reinterpret_cast<void**>(helper.GetAddressOf())))) return;
    SIZE dim=fitSize(pic.width,pic.height,size,size);
    BITMAPINFO bmi{};
    auto& h=bmi.bmiHeader;
    h.biSize=sizeof(h);h.biWidth=dim.cx;h.biHeight=-dim.cy;h.biBitCount=32;h.biPlanes=1;
    void* bits=nullptr;
    HBITMAP bitmap=CreateDIBSection(nullptr,&bmi,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!bitmap) return;
    auto* dest=static_cast<BYTE*>(bits);
    for(LONG y=0;y<dim.cy;++y) {
        const auto fromY=size_t(y)*pic.height/dim.cy;
        for(LONG x=0;x<dim.cx;++x) {
            const auto fromX=size_t(x)*pic.width/dim.cx;
            memcpy(dest,pic.pixels.data()+4*(fromY*pic.width+fromX),4);
            dest[3]=255;dest+=4;
        }
    }
    SHDRAGIMAGE image{};
    image.sizeDragImage=dim;
    image.ptOffset={dim.cx/2,dim.cy/2};
    image.hbmpDragImage=bitmap;
    image.crColorKey=CLR_NONE;
    if(FAILED(helper->InitializeFromBitmap(&image,data))) DeleteObject(bitmap);
}
inline void App::dragOut(Entry item) {
    if(transferring || !visible || !item.image || exiting) return;
    const bool current=selected() && selected()->key()==item.key();
    auto known=cache.find(item.key());
    if((current && !imageError.empty()) ||
       (known!=cache.end() && !known->second.pic && !(current && preview))) {
        error(L"图片尚未就绪，请等截图保存完成后再拖动");
        return;
    }
    struct Active {
        bool& flag;
        explicit Active(bool& value):flag(value){flag=true;}
        ~Active(){flag=false;}
    };
    try {
        {
            Active active(transferring);
            DragFile file(dragFiles,item);
            auto data=dragObject(file.path);
            auto thumb=cache.find(item.key());
            if(preview && selected() && selected()->key()==item.key())
                attachDragImage(data.Get(),*preview,px(112));
            else if(thumb!=cache.end() && thumb->second.pic)
                attachDragImage(data.Get(),*thumb->second.pic,px(112));
            ComPtr<IDropSource> source;
            source.Attach(new DropSource(exiting));
            DWORD effect=DROPEFFECT_NONE;
            HRESULT hr=performDrop(data.Get(),source.Get(),DROPEFFECT_COPY,&effect);
            if(hr==DRAGDROP_S_DROP && (effect&DROPEFFECT_COPY)) {
                file.accepted();
                if(!exiting) status(L"已拖出图片，原图保留");
            } else if(!exiting && FAILED(hr)) error(L"图片拖出失败，请换个位置或使用复制图片");
            else if(!exiting) status(L"已取消拖拽",ink::muted,1400);
        }
    } catch(const Failure& e) { if(!exiting) error(e.what); }
      catch(...) { if(!exiting) error(L"图片拖出失败，请重试"); }
    if(!exiting) cleanDragFiles();
}
} // namespace sj
