#pragma once
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <commctrl.h>
#include <commdlg.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace sj {
using std::wstring;
using std::vector;
using std::move;
using std::unique_ptr;
using std::make_unique;
using std::to_wstring;
using Microsoft::WRL::ComPtr;
using Bytes = vector<BYTE>;
using Int = long long;
constexpr Int Second = 10000000;
constexpr size_t KiB = 1024;
constexpr size_t MiB = 1024 * KiB;
constexpr size_t TextLimit = 256*KiB;
constexpr size_t EncodedLimit = 16*MiB;
constexpr size_t PixelLimit = 24*1024*1024;
constexpr size_t RawLimit = 4*PixelLimit+4096;
constexpr wchar_t AppName[] = L"拾剪";
constexpr wchar_t WindowClass[] = L"ShiJian.Local.MainWindow.v1";

struct Failure {
    wstring what;
    explicit Failure(wstring explanation) : what(move(explanation)) {}
};
inline void require(bool ok, const wchar_t* error) { if (!ok) throw Failure(error); }
inline void check(HRESULT hr, const wchar_t* error) { require(SUCCEEDED(hr), error); }
inline Int ticks(FILETIME time) { return (Int(time.dwHighDateTime)<<32) | time.dwLowDateTime; }
inline FILETIME fileTime(Int time) { return {DWORD(time), DWORD(time>>32)}; }
inline Int now() { FILETIME ft; GetSystemTimeAsFileTime(&ft); return ticks(ft); }
inline SYSTEMTIME localTime(Int time) {
    auto utc = fileTime(time);
    FILETIME local{};
    SYSTEMTIME st{};
    FileTimeToLocalFileTime(&utc, &local);
    FileTimeToSystemTime(&local, &st);
    return st;
}
inline wstring formatTime(Int time, bool shortForm=false) {
    const auto st = localTime(time);
    const auto today = localTime(now());
    wchar_t buf[64]{};
    if (shortForm && today.wYear==st.wYear && today.wMonth==st.wMonth && today.wDay==st.wDay)
        swprintf(buf,64,L"今天  %02u:%02u:%02u",st.wHour,st.wMinute,st.wSecond);
    else if (shortForm && today.wYear==st.wYear)
        swprintf(buf,64,L"%02u 月 %02u 日  %02u:%02u", st.wMonth,st.wDay,st.wHour,st.wMinute);
    else
        swprintf(buf,64,L"%04u-%02u-%02u  %02u:%02u",st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute);
    return buf;
}
inline wstring formatSize(Int bytes) {
    if (bytes < Int(KiB)) return to_wstring(bytes)+L" B";
    if (bytes < Int(MiB)) return to_wstring((bytes+512)/KiB)+L" KB";
    wchar_t buf[48]{};
    swprintf(buf,48,L"%.1f MB",double(bytes)/MiB);
    return buf;
}
inline wstring folder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    HRESULT hr = SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &path);
    wstring s = SUCCEEDED(hr) && path ? path : L"";
    CoTaskMemFree(path);
    return s;
}
inline wstring join(const wstring& dir, const wstring& leaf) {
    return dir + (dir.empty() || dir.back() == L'\\' ? L"" : L"\\") + leaf;
}
inline wstring screenshotFolder() {
    auto path = folder(FOLDERID_Screenshots);
    if (path.empty()) {
        auto base = folder(FOLDERID_Pictures);
        if (!base.empty()) path = join(base,L"Screenshots");
    }
    return path;
}
inline wstring leafName(const wstring& path) {
    auto slash = path.find_last_of(L"\\/");
    return slash == wstring::npos ? path : path.substr(slash+1);
}
inline wstring exePath() {
    vector<wchar_t> buf(32768);
    const auto size = GetModuleFileNameW(nullptr,buf.data(),DWORD(buf.size()));
    return wstring(buf.data(),size);
}
inline bool contains(const wstring& data, const wstring& query) {
    return query.empty() || (!data.empty() && FindStringOrdinal(FIND_FROMSTART,data.data(),
        int(data.size()),query.data(),int(query.size()),TRUE)>=0);
}
inline bool imageName(const wstring& file) {
    const auto pos = file.find_last_of(L'.');
    if (pos == wstring::npos) return false;
    const wchar_t* ext = file.c_str()+pos;
    for (auto e : {L".png",L".jpg",L".jpeg",L".bmp"})
        if (_wcsicmp(ext,e)==0) return true;
    return false;
}
inline wstring singleLine(const wstring& s, size_t maxChars=90) {
    wstring out;
    for (auto c : s) {
        if (out.size() >= maxChars) break;
        if (c <= L' ' || c==0x3000) {
            if (!out.empty() && out.back()!=L' ') out.push_back(L' ');
        } else out.push_back(c);
    }
    if (!out.empty() && IS_HIGH_SURROGATE(out.back())) out.pop_back();
    return out;
}
inline Bytes byteString(const wstring& s) {
    const auto* p = reinterpret_cast<const BYTE*>(s.data());
    return Bytes(p, p+s.size()*sizeof(wchar_t));
}
inline wstring wideString(const Bytes& b) {
    require(b.size()%sizeof(wchar_t)==0,L"文字记录损坏");
    return b.empty()? wstring() : wstring(reinterpret_cast<const wchar_t*>(b.data()),b.size()/sizeof(wchar_t));
}
inline void wipe(Bytes& v) {
    if (!v.empty()) SecureZeroMemory(v.data(),v.size());
}
inline wstring windowText(HWND hwnd) {
    const auto len = GetWindowTextLengthW(hwnd);
    wstring s(len+1,L'\0');
    s.resize(GetWindowTextW(hwnd,s.data(),len+1));
    return s;
}
struct ComApartment {
    HRESULT status;
    explicit ComApartment(DWORD mode=COINIT_APARTMENTTHREADED) : status(CoInitializeEx(nullptr,mode)) {}
    ~ComApartment() { if (SUCCEEDED(status)) CoUninitialize(); }
};
struct UniqueHandle {
    HANDLE h;
    explicit UniqueHandle(HANDLE h_=nullptr): h(h_) {}
    UniqueHandle(const UniqueHandle&)=delete;
    UniqueHandle& operator=(const UniqueHandle&)=delete;
    ~UniqueHandle() { if (h && h!=INVALID_HANDLE_VALUE) CloseHandle(h); }
};
} // namespace sj
