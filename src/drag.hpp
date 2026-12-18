#pragma once
#include "clipboard.hpp"
#include <ole2.h>
#include <shlguid.h>

namespace sj {
// The UI thread already has an STA. OLE also needs its drag/drop services initialized.
struct OleSession {
    HRESULT result=OleInitialize(nullptr);
    OleSession()=default;
    OleSession(const OleSession&)=delete;
    ~OleSession() { if(SUCCEEDED(result)) OleUninitialize(); }
};

inline bool originalAvailable(const Entry& item) {
    WIN32_FILE_ATTRIBUTE_DATA attr{};
    if(item.path.empty() || !imageName(item.path) ||
       !GetFileAttributesExW(item.path.c_str(),GetFileExInfoStandard,&attr) ||
       (attr.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_OFFLINE|0x00400000))) return false;
    return ticks(attr.ftLastWriteTime)==item.fileStamp &&
        (item.id || ((Int(attr.nFileSizeHigh)<<32)|attr.nFileSizeLow)==item.size);
}

// File-only drop targets need a real path, even for a clipboard capture. Never use the
// screenshots directory, never modify original files, and never export on a simple click.
class DragCache {
    wstring root,dir;
    static constexpr Int lifetime=30*60*Second;
    static bool ours(const wchar_t* file) {
        const wstring name(file);
        if(name.size()!=8+32+4 || name.compare(0,8,L"ShiJian-") || name.compare(40,4,L".png")) return false;
        for(size_t i=8;i<40;++i) if(!iswxdigit(name[i])) return false;
        return true;
    }
    bool safeDirectory() const {
        if(dir.empty()) return false;
        auto attr=GetFileAttributesW(dir.c_str());
        return attr!=INVALID_FILE_ATTRIBUTES && (attr&FILE_ATTRIBUTE_DIRECTORY) && !(attr&FILE_ATTRIBUTE_REPARSE_POINT);
    }
public:
    void init(const wstring& dataRoot) { root=dataRoot;dir=join(root,L"DragCache"); }
    wstring temporary(Int id) const {
        require(id>0 && !root.empty(),L"找不到原图，请按 F5 刷新");
        Bytes png;
        {
            Database reader;
            reader.openReadOnly(join(root,L"history.sqlite"));
            png=History::stored(reader,id);
        }
        struct Erase { Bytes& data; ~Erase(){wipe(data);} } erase{png};
        require(pngSignature(png) && png.size()<=EncodedLimit,L"这条图片记录无法拖出，请重新截图");
        const auto msg=L"无法创建临时图片，请检查本机数据目录和可用空间";
        if(!CreateDirectoryW(dir.c_str(),nullptr)) require(GetLastError()==ERROR_ALREADY_EXISTS,msg);
        require(safeDirectory(),msg);
        GUID guid{};
        check(CoCreateGuid(&guid),msg);
        wstring name=L"ShiJian-";
        constexpr auto hex=L"0123456789abcdef";
        const auto bytes=reinterpret_cast<const BYTE*>(&guid);
        for(size_t i=0;i<sizeof(guid);++i){ name+=hex[bytes[i]>>4];name+=hex[bytes[i]&15]; }
        const auto path=join(dir,name+L".png");
        bool ok=false;
        {
            UniqueHandle file(CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,
                                           FILE_ATTRIBUTE_TEMPORARY|FILE_ATTRIBUTE_NOT_CONTENT_INDEXED,nullptr));
            require(file.h!=INVALID_HANDLE_VALUE,msg);
            DWORD count=0;
            ok=WriteFile(file.h,png.data(),DWORD(png.size()),&count,nullptr) && count==png.size();
        }
        if(!ok) { DeleteFileW(path.c_str());throw Failure(msg); }
        return path;
    }
    // Return milliseconds until the next cleanup. Nothing to poll when the cache is empty.
    UINT sweep(Int current,bool exiting=false) const {
        if(!safeDirectory()) return 0;
        FolderSearch find;
        WIN32_FIND_DATAW info{};
        find.handle=FindFirstFileW(join(dir,L"ShiJian-*.png").c_str(),&info);
        if(find.handle==INVALID_HANDLE_VALUE) return 0;
        Int next=0;
        do {
            if ((info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) ||
                !(info.dwFileAttributes&FILE_ATTRIBUTE_TEMPORARY) || !ours(info.cFileName)) continue;
            Int age=current-ticks(info.ftLastWriteTime);
            Int wait=lifetime-age;
            if(exiting || age<0 || wait<=0) {
                if(DeleteFileW(join(dir,info.cFileName).c_str())) continue;
                wait=60*Second; // Another program may still have the PNG open.
            }
            if(!next || wait<next) next=wait;
        } while(FindNextFileW(find.handle,&info));
        return next?UINT(std::max<Int>(1000,next/10000+1)):0;
    }
};

struct DragFile {
    wstring path;
    bool temporary=false;
    DragFile(const DragCache& cache,const Entry& item) {
        require(item.image && !item.damaged,L"请选择可用的图片");
        if(originalAvailable(item)) path=item.path;
        else {path=cache.temporary(item.id);temporary=true;}
    }
    DragFile(const DragFile&)=delete;
    ~DragFile(){ if(temporary) DeleteFileW(path.c_str()); }
    // A receiving application may open the attachment asynchronously after Drop returns.
    void accepted(){temporary=false;}
};

class DropSource final:public IDropSource {
    LONG refs=1;
    const bool& closing;
public:
    explicit DropSource(const bool& cancel):closing(cancel){}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** result) override {
        if(!result) return E_POINTER;
        *result=nullptr;
        if(iid!=IID_IUnknown && iid!=IID_IDropSource) return E_NOINTERFACE;
        *result=static_cast<IDropSource*>(this);AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {return InterlockedIncrement(&refs);}
    ULONG STDMETHODCALLTYPE Release() override {
        auto n=InterlockedDecrement(&refs);if(!n)delete this;return n;
    }
    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escape,DWORD keys) override {
        if(escape || closing || (keys&(MK_RBUTTON|MK_MBUTTON))) return DRAGDROP_S_CANCEL;
        return (keys&MK_LBUTTON)?S_OK:DRAGDROP_S_DROP;
    }
    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override {return DRAGDROP_S_USEDEFAULTCURSORS;}
};

// CF_HDROP for attachments and Explorer, plus delayed original-resolution PNG/DIB
// for image editors. No clipboard ownership changes and no eagerly decoded full frame.
class ImageData final:public IDataObject {
    LONG refs=1;
    wstring path;
    const CLIPFORMAT preferred=CLIPFORMAT(RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT));
    const CLIPFORMAT png=CLIPFORMAT(RegisterClipboardFormatW(L"PNG"));
    Bytes readPng() const {
        if(!_wcsicmp(PathFindExtensionW(path.c_str()),L".png")) {
            auto msg=L"图片文件无法读取";
            UniqueHandle file(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                                          nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr));
            LARGE_INTEGER size{};
            require(file.h!=INVALID_HANDLE_VALUE && GetFileSizeEx(file.h,&size) && size.QuadPart>0 &&
                    size.QuadPart<=64*Int(MiB),msg);
            Bytes bytes(size_t(size.QuadPart));
            DWORD count=0;
            require(ReadFile(file.h,bytes.data(),DWORD(bytes.size()),&count,nullptr) &&
                    count==bytes.size() && pngSignature(bytes),msg);
            return bytes;
        }
        Pictures pictures;
        return pictures.encode(pictures.file(path));
    }
public:
    explicit ImageData(const wstring& file):path(file){}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** result) override {
        if(!result)return E_POINTER;
        *result=nullptr;
        if(iid!=IID_IUnknown && iid!=IID_IDataObject) return E_NOINTERFACE;
        *result=static_cast<IDataObject*>(this);AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {return InterlockedIncrement(&refs);}
    ULONG STDMETHODCALLTYPE Release() override {
        auto n=InterlockedDecrement(&refs);if(!n)delete this;return n;
    }
    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* f) override {
        if(!f) return E_INVALIDARG;
        if(f->dwAspect!=DVASPECT_CONTENT) return DV_E_DVASPECT;
        if(f->lindex!=-1) return DV_E_LINDEX;
        if(!(f->tymed&TYMED_HGLOBAL)) return DV_E_TYMED;
        return (f->cfFormat==CF_HDROP || f->cfFormat==preferred || f->cfFormat==png ||
                f->cfFormat==CF_DIB) ? S_OK : DV_E_FORMATETC;
    }
    HRESULT STDMETHODCALLTYPE GetData(FORMATETC* f,STGMEDIUM* out) override {
        if(!out) return E_POINTER;
        *out={};
        auto valid=QueryGetData(f);
        if(FAILED(valid))return valid;
        try {
            ClipBlock block;
            if(f->cfFormat==preferred) {
                DWORD copy=DROPEFFECT_COPY;
                block.put(&copy,sizeof(copy));
            } else {
                Bytes data;
                if(f->cfFormat==CF_HDROP) data=fileDrop(path);
                else if(f->cfFormat==png) data=readPng();
                else {
                    auto pic=Pictures().file(path);
                    pic.flatten();
                    data=pic.dib();
                }
                block.put(data.data(),data.size());
            }
            out->tymed=TYMED_HGLOBAL;
            out->hGlobal=block.detach();
            return S_OK;
        } catch(const Failure&) {return STG_E_READFAULT;}
          catch(...) {return E_OUTOFMEMORY;}
    }
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD direction,IEnumFORMATETC** out) override {
        if(!out)return E_POINTER;
        *out=nullptr;
        if(direction!=DATADIR_GET)return E_NOTIMPL;
        FORMATETC formats[]={
            {CF_HDROP,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL},
            {preferred,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL},
            {png,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL},
            {CF_DIB,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL}
        };
        return SHCreateStdEnumFmtEtc(UINT(std::size(formats)),formats,out);
    }
    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*,STGMEDIUM*) override {return DATA_E_FORMATETC;}
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*,FORMATETC* out) override {
        if(out) out->ptd=nullptr;
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC*,STGMEDIUM*,BOOL) override {return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*,DWORD,IAdviseSink*,DWORD*) override {return OLE_E_ADVISENOTSUPPORTED;}
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override {return OLE_E_ADVISENOTSUPPORTED;}
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override {return OLE_E_ADVISENOTSUPPORTED;}
};

inline ComPtr<IDataObject> dragObject(const wstring& file) {
    ComPtr<IDataObject> image;
    image.Attach(new ImageData(file));
    // Add the Shell's native file formats and drag image support to our bitmap formats.
    PIDLIST_ABSOLUTE parent=ILCreateFromPathW(file.c_str());
    if(!parent) return image;
    auto child=ILClone(ILFindLastID(parent));
    ComPtr<IDataObject> shell;
    if(child && ILRemoveLastID(parent)) {
        PCUITEMID_CHILD children[]={child};
        SHCreateDataObject(parent,1,children,image.Get(),IID_IDataObject,reinterpret_cast<void**>(shell.GetAddressOf()));
    }
    ILFree(child);ILFree(parent);
    if(!shell)return image;
    FORMATETC bitmap{CF_DIB,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL};
    FORMATETC files{CF_HDROP,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL};
    if(shell->QueryGetData(&bitmap)!=S_OK || shell->QueryGetData(&files)!=S_OK) return image;
    return shell;
}
using DropOperation=HRESULT(WINAPI*)(IDataObject*,IDropSource*,DWORD,DWORD*);
} // namespace sj
