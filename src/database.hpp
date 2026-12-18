#pragma once
#include "common.hpp"

// The worker owns the writer. Dragging a clipboard-only picture uses a short-lived reader.
extern "C" {
struct sqlite3;
struct sqlite3_stmt;
int sqlite3_open16(const void*,sqlite3**);
int sqlite3_open_v2(const char*,sqlite3**,int,const char*);
int sqlite3_busy_timeout(sqlite3*,int);
int sqlite3_close_v2(sqlite3*);
int sqlite3_exec(sqlite3*,const char*,int(*)(void*,int,char**,char**),void*,char**);
const void* sqlite3_errmsg16(sqlite3*);
int sqlite3_prepare_v2(sqlite3*,const char*,int,sqlite3_stmt**,const char**);
int sqlite3_finalize(sqlite3_stmt*);
int sqlite3_step(sqlite3_stmt*);
int sqlite3_bind_int64(sqlite3_stmt*,int,long long);
int sqlite3_bind_blob(sqlite3_stmt*,int,const void*,int,void(*)(void*));
int sqlite3_bind_text16(sqlite3_stmt*,int,const void*,int,void(*)(void*));
long long sqlite3_column_int64(sqlite3_stmt*,int);
const void* sqlite3_column_blob(sqlite3_stmt*,int);
int sqlite3_column_bytes(sqlite3_stmt*,int);
const void* sqlite3_column_text16(sqlite3_stmt*,int);
int sqlite3_changes(sqlite3*);
}
namespace sj {
class Database {
    sqlite3* handle = nullptr;
public:
    Database()=default;
    Database(const Database&) = delete;
    ~Database() { if(handle) sqlite3_close_v2(handle); }
    void verify(int rc) const {
        if (rc == 0) return;
        auto msg = handle ? static_cast<const wchar_t*>(sqlite3_errmsg16(handle)) : nullptr;
        throw Failure(wstring(L"无法读写本地历史记录 · ")+(msg?msg:L"请检查磁盘空间和权限"));
    }
    void open(const wstring& path) {
        verify(sqlite3_open16(path.c_str(),&handle));
        verify(sqlite3_busy_timeout(handle,1800));
    }
    void openReadOnly(const wstring& path) {
        const auto n=WideCharToMultiByte(CP_UTF8,0,path.c_str(),-1,nullptr,0,nullptr,nullptr);
        require(n>0,L"历史记录路径无效");
        std::string utf8(n,'\0');
        require(WideCharToMultiByte(CP_UTF8,0,path.c_str(),-1,utf8.data(),n,nullptr,nullptr)==n,L"历史记录路径无效");
        verify(sqlite3_open_v2(utf8.c_str(),&handle,1 /* SQLITE_OPEN_READONLY */,nullptr));
        verify(sqlite3_busy_timeout(handle,120));
    }
    void exec(const char* sql) { verify(sqlite3_exec(handle, sql, nullptr, nullptr, nullptr)); }
    int changes() const { return sqlite3_changes(handle); }
    void transaction(const std::function<void()>& body) {
        exec("BEGIN IMMEDIATE");
        try { body(); exec("COMMIT"); }
        catch (...) { sqlite3_exec(handle,"ROLLBACK",nullptr,nullptr,nullptr); throw; }
    }
    class Statement {
        Database& db;
        sqlite3_stmt* stmt = nullptr;
        static void (*transient())(void*) {return reinterpret_cast<void(*)(void*)>(-1);}
    public:
        Statement(Database& d, const char* sql):db(d) {
            db.verify(sqlite3_prepare_v2(db.handle,sql,-1,&stmt,nullptr));
        }
        ~Statement() { if(stmt) sqlite3_finalize(stmt); }
        Statement(const Statement&) = delete;
        Statement& bind(int index,Int value) {
            db.verify(sqlite3_bind_int64(stmt,index,value)); return *this;
        }
        Statement& bind(int index,const wstring& value) {
            db.verify(sqlite3_bind_text16(stmt,index,value.c_str(),int(value.size()*2),transient())); return *this;
        }
        Statement& bind(int index,const Bytes& value) {
            db.verify(sqlite3_bind_blob(stmt,index,value.data(),int(value.size()),transient())); return *this;
        }
        bool row() {
            int rc = sqlite3_step(stmt);
            if (rc==100) return true;
            if (rc!=101) db.verify(rc);
            return false;
        }
        Int number(int index) const { return sqlite3_column_int64(stmt,index); }
        wstring string(int index) const {
            auto p=static_cast<const wchar_t*>(sqlite3_column_text16(stmt,index));
            return p ? wstring(p) : wstring();
        }
        Bytes bytes(int index) const {
            auto p=static_cast<const BYTE*>(sqlite3_column_blob(stmt,index));
            auto len=sqlite3_column_bytes(stmt,index);
            return p && len>0 ? Bytes(p,p+len) : Bytes();
        }
    };
};
using Statement = Database::Statement;

inline Bytes protect(const Bytes& input, bool encrypt=true) {
    DATA_BLOB in{DWORD(input.size()),const_cast<BYTE*>(input.data())};
    DATA_BLOB out{};
    const auto ok = encrypt
        ? CryptProtectData(&in,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out)
        : CryptUnprotectData(&in,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out);
    require(ok,encrypt?L"Windows 加密失败，未保存本次记录":L"当前 Windows 账户无法解密这条记录");
    struct ClearOutput {
        DATA_BLOB& data;
        ~ClearOutput() { SecureZeroMemory(data.pbData,data.cbData); LocalFree(data.pbData); }
    } cleanup{out};
    return Bytes(out.pbData,out.pbData+out.cbData);
}

// HMAC makes the de-duplication index useless for guessing short strings from a copied DB.
class Identity {
    BCRYPT_ALG_HANDLE alg = nullptr;
    Bytes secret;
public:
    Identity()=default;
    Identity(const Identity&)=delete;
    ~Identity() { wipe(secret); if (alg) BCryptCloseAlgorithmProvider(alg,0); }
    void init(Database& db) {
        require(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,BCRYPT_ALG_HANDLE_HMAC_FLAG)>=0,
                L"无法初始化本机去重密钥");
        Statement q(db,"SELECT value FROM config WHERE name='secret'");
        if (q.row()) secret=protect(q.bytes(0),false);
        else {
            secret.resize(32);
            require(BCryptGenRandom(nullptr,secret.data(),DWORD(secret.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0,
                    L"无法生成本机去重密钥");
            Statement(db,"INSERT INTO config(name,value) VALUES('secret',?)").bind(1,protect(secret)).row();
        }
        require(secret.size()==32,L"历史记录密钥损坏");
    }
    Bytes digest(const void* data,size_t len,DWORD width=0,DWORD height=0) const {
        const wchar_t* error=L"无法核对重复记录";
        BCRYPT_HASH_HANDLE h=nullptr;
        require(BCryptCreateHash(alg,&h,nullptr,0,const_cast<BYTE*>(secret.data()),ULONG(secret.size()),0)>=0,error);
        struct Close { BCRYPT_HASH_HANDLE h; ~Close(){BCryptDestroyHash(h);} } guard{h};
        DWORD header[] = {width,height};
        Bytes result(32);
        require(BCryptHashData(h,reinterpret_cast<BYTE*>(header),sizeof(header),0)>=0 &&
                BCryptHashData(h,(BYTE*)data,ULONG(len),0)>=0 &&
                BCryptFinishHash(h,result.data(),DWORD(result.size()),0)>=0,error);
        return result;
    }
};
} // namespace sj
