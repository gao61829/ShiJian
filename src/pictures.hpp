#pragma once
#include "common.hpp"

namespace sj {
struct Picture {
    UINT width=0, height=0, originalWidth=0, originalHeight=0;
    Bytes pixels; // top-down, straight-alpha BGRA

    void allocate(UINT w,UINT h) {
        require(w && h && w<=65535 && h<=65535 && uint64_t(w)*h<=PixelLimit,
                L"图片过大或宽高无效，最多支持 2,516 万像素");
        width=originalWidth=w; height=originalHeight=h;
        pixels.resize(size_t(w)*h*4);
    }
    void flatten() {
        for (size_t i=0; i<pixels.size(); i+=4) {
            unsigned a=pixels[i+3];
            if (a==255) continue;
            for (int c=0;c<3;++c) pixels[i+c]=BYTE((pixels[i+c]*a+255*(255-a)+127)/255);
            pixels[i+3]=255;
        }
    }
    Bytes dib() const {
        // Plain CF_DIB for apps that cannot use the PNG clipboard format.
        BITMAPINFOHEADER header{};
        header.biSize=sizeof(header);
        header.biWidth=LONG(width); header.biHeight=LONG(height);
        header.biPlanes=1; header.biBitCount=32;
        header.biSizeImage=DWORD(pixels.size());
        Bytes out(sizeof(header)+pixels.size());
        memcpy(out.data(),&header,sizeof(header));
        const auto pitch=size_t(width)*4;
        for(UINT y=0;y<height;++y)
            memcpy(out.data()+sizeof(header)+y*pitch,pixels.data()+(height-1-y)*pitch,pitch);
        return out;
    }
    static Picture fromDib(Bytes bytes) {
        const auto bad=L"剪贴板位图格式不受支持";
        BITMAPINFOHEADER h{};
        require(bytes.size()>=sizeof(h),bad);
        memcpy(&h,bytes.data(),sizeof(h));
        require(h.biSize>=sizeof(h) && h.biSize<=bytes.size() && h.biWidth>0 &&
                h.biHeight!=0 && h.biHeight!=LONG_MIN && h.biPlanes==1 &&
                (h.biBitCount==24 || h.biBitCount==32) &&
                (h.biCompression==BI_RGB || h.biCompression==BI_BITFIELDS),bad);
        size_t pos=h.biSize;
        bool alpha=false;
        if (h.biCompression==BI_BITFIELDS) {
            DWORD mask[4]{};
            require(bytes.size()>=sizeof(h)+12 && (pos==sizeof(h) || pos>=sizeof(h)+12),bad);
            memcpy(mask,bytes.data()+sizeof(h),pos>=sizeof(h)+16 ? 16 : 12);
            require(mask[0]==0xff0000 && mask[1]==0xff00 && mask[2]==0xff,bad);
            alpha=mask[3]==0xff000000 && h.biBitCount==32;
            if (pos==sizeof(h)) pos+=12;
        }
        pos+=size_t(h.biClrUsed)*sizeof(RGBQUAD);
        const auto w=UINT(h.biWidth), rows=UINT(std::abs(h.biHeight));
        const auto stride=((size_t(w)*h.biBitCount+31)/32)*4;
        require(pos<bytes.size() && rows<=(bytes.size()-pos)/stride,bad);
        Picture p;
        if(h.biBitCount==32) {
            // Take ownership of the clipboard snapshot. A second 4K BGRA frame
            // would otherwise consume another 31.6 MiB until encoding starts.
            memmove(bytes.data(),bytes.data()+pos,rows*stride);
            p.pixels=move(bytes);
            p.allocate(w,rows);
            if(h.biHeight>0) {
                Bytes row(stride);
                for(UINT y=0;y<rows/2;++y) {
                    auto top=p.pixels.data()+y*stride;
                    auto bottom=p.pixels.data()+(rows-1-y)*stride;
                    memcpy(row.data(),top,stride);
                    memcpy(top,bottom,stride);
                    memcpy(bottom,row.data(),stride);
                }
            }
            if(!alpha) for(size_t i=3;i<p.pixels.size();i+=4) p.pixels[i]=255;
            return p;
        }
        p.allocate(w,rows);
        for (UINT y=0;y<rows;++y) {
            const BYTE* s=bytes.data()+pos+stride*(h.biHeight>0?rows-1-y:y);
            BYTE* d=p.pixels.data()+size_t(y)*w*4;
            for (UINT x=0;x<w;++x,s+=3,d+=4) {
                d[0]=s[0]; d[1]=s[1]; d[2]=s[2]; d[3]=255;
            }
        }
        return p;
    }
};

inline SIZE fitSize(UINT w,UINT h,UINT maxWidth,UINT maxHeight,bool enlarge=false) {
    if (!w || !h || !maxWidth || !maxHeight) return {LONG(w),LONG(h)};
    const auto ratio=std::min(double(maxWidth)/w,double(maxHeight)/h);
    const auto factor=enlarge?ratio:std::min(1.0,ratio);
    return {std::max(1L,std::lround(w*factor)),std::max(1L,std::lround(h*factor))};
}
inline bool pngSignature(const Bytes& image) {
    const BYTE signature[]={137,80,78,71,13,10,26,10};
    return image.size()>=sizeof(signature) && memcmp(image.data(),signature,sizeof(signature))==0;
}

class Pictures {
    ComPtr<IWICImagingFactory> factory;
    static constexpr auto decodeError=L"图片无法读取，文件可能已移动、损坏或正在保存";
    static constexpr auto encodeError=L"无法将位图转换为 PNG";
    Picture scaled(IWICBitmapDecoder* decoder,UINT maxW,UINT maxH) {
        ComPtr<IWICBitmapFrameDecode> frame;
        check(decoder->GetFrame(0,frame.GetAddressOf()),decodeError);
        UINT w=0,h=0;
        check(frame->GetSize(&w,&h),decodeError);
        require(w && h && w<=65535 && h<=65535 && uint64_t(w)*h<=PixelLimit,L"图片超过 2,516 万像素，请从文件夹打开原图");
        auto size=fitSize(w,h,maxW,maxH);
        Picture pic;
        pic.allocate(size.cx,size.cy);
        pic.originalWidth=w; pic.originalHeight=h;
        ComPtr<IWICBitmapScaler> scaler;
        IWICBitmapSource* src=frame.Get();
        if (w!=pic.width || h!=pic.height) {
            check(factory->CreateBitmapScaler(scaler.GetAddressOf()),decodeError);
            check(scaler->Initialize(src,pic.width,pic.height,WICBitmapInterpolationModeFant),decodeError);
            src=scaler.Get();
        }
        ComPtr<IWICFormatConverter> converter;
        check(factory->CreateFormatConverter(converter.GetAddressOf()),decodeError);
        check(converter->Initialize(src,GUID_WICPixelFormat32bppBGRA,WICBitmapDitherTypeNone,
                                    nullptr,0,WICBitmapPaletteTypeCustom),decodeError);
        check(converter->CopyPixels(nullptr,pic.width*4,UINT(pic.pixels.size()),pic.pixels.data()),decodeError);
        return pic;
    }
public:
    Pictures() {
        check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,
                IID_IWICImagingFactory,reinterpret_cast<void**>(factory.GetAddressOf())), L"无法启动 Windows 图像解码器");
    }
    Picture file(const wstring& path,UINT maxW=0,UINT maxH=0) {
        WIN32_FILE_ATTRIBUTE_DATA info{};
        require(GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&info) &&
                !(info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_OFFLINE)),decodeError);
        require(!info.nFileSizeHigh && info.nFileSizeLow<=64*MiB,L"原文件超过 64 MB，请从文件夹打开");
        ComPtr<IWICBitmapDecoder> decoder;
        check(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,
                                               decoder.GetAddressOf()),decodeError);
        return scaled(decoder.Get(),maxW,maxH);
    }
    Picture png(const Bytes& bytes, UINT maxW=0,UINT maxH=0) {
        require(pngSignature(bytes),decodeError);
        ComPtr<IWICStream> stream;
        check(factory->CreateStream(stream.GetAddressOf()),decodeError);
        check(stream->InitializeFromMemory(const_cast<BYTE*>(bytes.data()),DWORD(bytes.size())),decodeError);
        ComPtr<IWICBitmapDecoder> decoder;
        check(factory->CreateDecoder(GUID_ContainerFormatPng,nullptr,decoder.GetAddressOf()),decodeError);
        check(decoder->Initialize(stream.Get(),WICDecodeMetadataCacheOnDemand),decodeError);
        return scaled(decoder.Get(),maxW,maxH);
    }
    Bytes encode(const Picture& pic) {
        ComPtr<IStream> stream;
        check(CreateStreamOnHGlobal(nullptr,TRUE,stream.GetAddressOf()),encodeError);
        ComPtr<IWICBitmapEncoder> encoder;
        check(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,encoder.GetAddressOf()),encodeError);
        check(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache),encodeError);
        ComPtr<IWICBitmapFrameEncode> frame;
        check(encoder->CreateNewFrame(frame.GetAddressOf(),nullptr),encodeError);
        check(frame->Initialize(nullptr),encodeError);
        check(frame->SetSize(pic.width,pic.height),encodeError);
        auto format=GUID_WICPixelFormat32bppBGRA;
        check(frame->SetPixelFormat(&format),encodeError);
        require(IsEqualGUID(format,GUID_WICPixelFormat32bppBGRA),encodeError);
        check(frame->WritePixels(pic.height,pic.width*4,UINT(pic.pixels.size()),const_cast<BYTE*>(pic.pixels.data())),encodeError);
        check(frame->Commit(),encodeError);
        check(encoder->Commit(),encodeError);
        STATSTG stat{};
        check(stream->Stat(&stat,STATFLAG_NONAME),encodeError);
        require(stat.cbSize.QuadPart>0 && stat.cbSize.QuadPart<=RawLimit,encodeError);
        Bytes result(static_cast<size_t>(stat.cbSize.QuadPart));
        check(stream->Seek({},STREAM_SEEK_SET,nullptr),encodeError);
        ULONG read=0;
        check(stream->Read(result.data(),ULONG(result.size()),&read),encodeError);
        require(read==result.size(),encodeError);
        return result;
    }
};

inline void savePng(const wstring& path, const Bytes& bytes) {
    require(pngSignature(bytes),L"导出数据不是 PNG 图片");
    // Do not truncate an existing destination unless writing its replacement succeeded.
    wchar_t suffix[60]{};
    swprintf(suffix,60,L".%lu.%lld.tmp",GetCurrentProcessId(),now());
    wstring temp=path+suffix;
    {
        UniqueHandle file(CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
        require(file.h!=INVALID_HANDLE_VALUE,L"无法在所选文件夹创建图片");
        DWORD written=0;
        if (!WriteFile(file.h,bytes.data(),DWORD(bytes.size()),&written,nullptr) || written!=bytes.size()) {
            CloseHandle(file.h); file.h=nullptr;
            DeleteFileW(temp.c_str());
            throw Failure(L"图片写入失败，请检查可用磁盘空间");
        }
    }
    if (!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str());
        throw Failure(L"无法保存图片，请换个文件名重试");
    }
}
} // namespace sj
