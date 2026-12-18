#pragma once
#include "history.hpp"

namespace sj {
struct ClipLock {
    bool acquired;
    explicit ClipLock(HWND owner): acquired(OpenClipboard(owner)!=FALSE) {}
    ~ClipLock(){ if(acquired) CloseClipboard(); }
    ClipLock(const ClipLock&)=delete;
};
struct GlobalView {
    HGLOBAL memory;
    const BYTE* bytes;
    size_t length;
    explicit GlobalView(UINT format) : memory(GetClipboardData(format)),
        bytes(memory ? static_cast<const BYTE*>(GlobalLock(memory)) : nullptr),
        length(bytes ? GlobalSize(memory) : 0) {}
    ~GlobalView(){ if(bytes) GlobalUnlock(memory); }
    GlobalView(const GlobalView&)=delete;
};
class ClipBlock {
    HGLOBAL memory=nullptr;
public:
    ClipBlock()=default;
    ClipBlock(const ClipBlock&)=delete;
    ~ClipBlock(){ if(memory) GlobalFree(memory); }
    void put(const void* src,size_t len, size_t nulBytes=0) {
        auto msg=L"内存不足，无法复制";
        memory=GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,len+nulBytes);
        require(memory!=nullptr,msg);
        auto p=GlobalLock(memory);
        require(p!=nullptr,msg);
        memcpy(p,src,len);
        GlobalUnlock(memory);
    }
    bool transfer(UINT format) {
        if (!memory || !SetClipboardData(format,memory)) return false;
        memory=nullptr;
        return true;
    }
    HGLOBAL detach() { return std::exchange(memory,nullptr); }
};
inline Bytes fileDrop(const wstring& path) {
    DROPFILES drop{};
    drop.pFiles=sizeof(DROPFILES);drop.fWide=TRUE;
    Bytes data(sizeof(drop)+path.size()*sizeof(wchar_t)+2*sizeof(wchar_t));
    memcpy(data.data(),&drop,sizeof(drop));
    memcpy(data.data()+sizeof(drop),path.data(),path.size()*sizeof(wchar_t));
    return data;
}
struct Outgoing {
    Bytes png,dib;
    wstring text,file;
    bool hide=false;
};
class Clipboard {
    UINT png=RegisterClipboardFormatW(L"PNG");
    UINT exclude=RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    UINT history=RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    UINT noCloud=RegisterClipboardFormatW(L"CanUploadToCloudClipboard");
    UINT privateFlag=RegisterClipboardFormatW(L"Clipboard Viewer Ignore");
    UINT privateFlag2=RegisterClipboardFormatW(L"application/x-kde-passwordManagerHint");
    DWORD last=0;
    bool blocked() const {
        if(IsClipboardFormatAvailable(exclude) || IsClipboardFormatAvailable(privateFlag) ||
           IsClipboardFormatAvailable(privateFlag2)) return true;
        if (IsClipboardFormatAvailable(history)) {
            GlobalView data(history);
            DWORD permission=0;
            if (data.length>=sizeof(permission)) memcpy(&permission,data.bytes,sizeof(permission));
            if (permission!=1) return true;
        }
        return false;
    }
public:
    enum Status { Ignore, Busy, Collected };
    void skipCurrent() { last=GetClipboardSequenceNumber(); }
    Status read(HWND owner,const Settings& settings,Capture& item) {
        DWORD seq=GetClipboardSequenceNumber();
        if (settings.paused || (!settings.text && !settings.image) || (seq && seq==last)) return Ignore;
        ClipLock lock(owner);
        if (!lock.acquired) return Busy;
        last=GetClipboardSequenceNumber();
        auto source=GetClipboardOwner();
        if ((owner && (source==owner || (source && IsChild(owner,source)))) ||
            blocked() || IsClipboardFormatAvailable(CF_HDROP)) return Ignore;
        item.stamp=now();
        if (settings.image && IsClipboardFormatAvailable(png)) {
            GlobalView data(png);
            if (data.length>EncodedLimit) throw Failure(L"图片大于 16 MB，本次未记录");
            if(data.length>=8) {
                item.data.assign(data.bytes,data.bytes+data.length);
                if (pngSignature(item.data)) {
                    item.format=Format::Png;
                    return Collected;
                }
                item.data.clear();
            }
        }
        if (settings.text && IsClipboardFormatAvailable(CF_UNICODETEXT)) {
            GlobalView data(CF_UNICODETEXT);
            if (data.length>=2) {
                const auto* s=reinterpret_cast<const wchar_t*>(data.bytes);
                auto maxLen=std::min(data.length/2,TextLimit/2+1);
                const wchar_t* end=wmemchr(s,L'\0',maxLen);
                if(!end && maxLen>TextLimit/2) throw Failure(L"文字大于 256 KB，本次未记录");
                auto count=end?size_t(end-s):maxLen;
                if (count) {
                    item.data.assign(data.bytes,data.bytes+count*2);
                    item.format=Format::Text;
                    return Collected;
                }
            }
        }
        if (settings.image && IsClipboardFormatAvailable(CF_DIB)) {
            GlobalView data(CF_DIB);
            require(data.length<=RawLimit,L"剪贴板位图过大，本次未记录");
            if(data.length>=sizeof(BITMAPINFOHEADER)) {
                item.data.assign(data.bytes,data.bytes+data.length);
                item.format=Format::Dib;
                return Collected;
            }
        }
        return Ignore;
    }
    bool publish(HWND owner,const Outgoing& value) {
        // Prepare every allocation before taking clipboard ownership. No encoding while locked.
        ClipBlock primary,alternate,cloud;
        const bool text=!value.text.empty();
        const bool file=!value.file.empty();
        const UINT type=file?CF_HDROP:text?CF_UNICODETEXT:CF_DIB;
        UINT secondary=png;
        if(file) {
            require(PathFileExistsW(value.file.c_str()) && !PathIsDirectoryW(value.file.c_str()),
                    L"找不到原文件，请按 F5 刷新列表");
            auto data=fileDrop(value.file);
            primary.put(data.data(),data.size());
            DWORD effect=DROPEFFECT_COPY;
            secondary=RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT);
            alternate.put(&effect,sizeof(effect));
        } else if (text) primary.put(value.text.data(),value.text.size()*2,2);
        else {
            require(!value.dib.empty(),L"图片暂未准备好");
            primary.put(value.dib.data(),value.dib.size());
            if(!value.png.empty()) alternate.put(value.png.data(),value.png.size());
        }
        DWORD off=0;
        cloud.put(&off,sizeof(off));
        ClipLock lock(owner);
        if(!lock.acquired) return false;
        require(EmptyClipboard()!=FALSE,L"无法写入剪贴板");
        bool ok=primary.transfer(type);
        if(file && ok) alternate.transfer(secondary);
        else if(!text && !value.png.empty()) ok=alternate.transfer(png)||ok;
        cloud.transfer(noCloud);
        last=GetClipboardSequenceNumber();
        require(ok,L"写入剪贴板失败，请重试");
        return true;
    }
};
inline Outgoing copyImage(History& history,const Entry& entry,bool hide) {
    Outgoing out;
    out.hide=hide;
    Picture pic;
    if(entry.id) {
        out.png=history.stored(entry.id);
        pic=history.pictures().png(out.png);
    } else {
        pic=history.load(entry);
        // Preserve transparency in PNG-aware destinations; opaque screenshots only need CF_DIB.
        for(size_t i=3;i<pic.pixels.size();i+=4) if(pic.pixels[i]!=255) {
            out.png=history.pictures().encode(pic);
            break;
        }
    }
    pic.flatten();
    out.dib=pic.dib();
    return out;
}
} // namespace sj
