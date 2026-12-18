#pragma once
#include "database.hpp"
#include "pictures.hpp"

namespace sj {
enum class Format { Text, Png, Dib };
struct Capture {
    Format format=Format::Text;
    Int stamp=0;
    Bytes data;
};
struct Settings {
    bool paused=false, text=true, image=true, folderEnabled=true;
    int limit=200, hotkey=0;
    wstring customFolder;
    wstring directory() const { return customFolder.empty()?screenshotFolder():customFolder; }
};
struct Entry {
    Int id=0, stamp=0, fileStamp=0, size=0;
    bool image=false, star=false, damaged=false;
    wstring path, text;
    // A captured screenshot may also be present in the user's screenshot folder.
    // In that case the row carries both its local id and its source path.
    wstring key() const {
        return id? L"c"+to_wstring(id): L"f"+to_wstring(fileStamp)+L"/"+to_wstring(size)+L"/"+path;
    }
    wstring title() const {
        if (damaged) return L"文字记录暂时无法解密";
        if (!image) return singleLine(text);
        return path.empty() ? L"剪贴板图片" : leafName(path);
    }
    bool matches(int tab,const wstring& query) const {
        if ((tab==1 && !image) || (tab==2 && image) || (tab==3 && !star)) return false;
        return query.empty() || (image?contains(title(),query):contains(text,query)) ||
               contains(formatTime(stamp),query) || contains(formatTime(stamp,true),query);
    }
    Entry reference() const {
        Entry r;
        r.id=id; r.stamp=stamp; r.size=size; r.fileStamp=fileStamp; r.image=image;
        r.star=star; r.path=path; r.damaged=damaged;
        return r;
    }
};
struct Roster {
    vector<Entry> entries;
    size_t fileCount=0;
    bool folderMissing=false, fileLimit=false;
};
struct FolderSearch {
    HANDLE handle=INVALID_HANDLE_VALUE;
    ~FolderSearch() { if(handle!=INVALID_HANDLE_VALUE) FindClose(handle); }
};
inline void scanFolder(const wstring& dir,Roster& out) {
    // Directory enumeration fetches no image bytes. Offline cloud placeholders are not hydrated.
    WIN32_FIND_DATAW fd{};
    FolderSearch search;
    if (!dir.empty()) search.handle=FindFirstFileExW(join(dir,L"*").c_str(),FindExInfoBasic,&fd,
                    FindExSearchNameMatch,nullptr,FIND_FIRST_EX_LARGE_FETCH);
    if (search.handle==INVALID_HANDLE_VALUE) {
        out.folderMissing=dir.empty() || GetLastError()!=ERROR_FILE_NOT_FOUND;
        return;
    }
    do {
        if (fd.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM|
            FILE_ATTRIBUTE_OFFLINE|0x00400000 /* RECALL_ON_DATA_ACCESS */)) continue;
        if (!imageName(fd.cFileName) || (!fd.nFileSizeHigh && !fd.nFileSizeLow)) continue;
        if (out.fileCount>=20000) { out.fileLimit=true; break; }
        Entry e;
        e.image=true;
        e.stamp=e.fileStamp=ticks(fd.ftLastWriteTime);
        e.size=(Int(fd.nFileSizeHigh)<<32) | fd.nFileSizeLow;
        e.path=join(dir,fd.cFileName);
        out.entries.push_back(move(e));
        ++out.fileCount;
    } while (FindNextFileW(search.handle,&fd));
}
inline bool newestFirst(const Entry& a,const Entry& b) {
    if (a.stamp!=b.stamp) return a.stamp>b.stamp;
    if (a.id!=b.id) return a.id>b.id;
    return a.path>b.path;
}

class History {
    Database db;
    Identity identity;
    unique_ptr<Pictures> imaging;
    // Only metadata and keyed digests survive a view refresh, never decoded screenshots.
    std::map<wstring,Bytes> nearby;
    static constexpr Int ClipBudget=96*MiB, TextBudget=4*MiB;
    static constexpr int Stars=100;

    void prune(int limit) {
        // The index-only walk avoids reading image payloads when enforcing either cap.
        Statement q(db,"SELECT id,kind,bytes FROM clips WHERE star=0 ORDER BY stamp DESC,id DESC");
        Int total=0, letters=0;
        vector<Int> evict;
        int count=0;
        while (q.row()) {
            Int size=q.number(2);
            bool text=q.number(1)==0;
            if (count>=limit || total+size>ClipBudget || (text && letters+size>TextBudget)) {
                evict.push_back(q.number(0));
                continue;
            }
            ++count; total+=size;
            if(text) letters+=size;
        }
        for(auto id:evict) Statement(db,"DELETE FROM clips WHERE id=? AND star=0").bind(1,id).row();
    }
    void fileFlag(const Entry& e,int state) {
        if (e.path.empty()) return;
        if (!state) {
            Statement(db,"DELETE FROM files WHERE path=?").bind(1,e.path).row();
        } else {
            Statement(db,"INSERT OR REPLACE INTO files(path,stamp,state) VALUES(?,?,?)")
                .bind(1,e.path).bind(2,e.fileStamp).bind(3,state).row();
        }
    }
    Bytes digest(const Picture& p) const {
        return identity.digest(p.pixels.data(),p.pixels.size(),p.width,p.height);
    }
    Bytes fileDigest(const Entry& file) {
        auto key=file.key();
        auto i=nearby.find(key);
        if (i!=nearby.end()) return i->second;
        auto p=pictures().file(file.path);
        auto result=digest(p);
        if(nearby.size()>=512) nearby.erase(nearby.begin());
        nearby.emplace(move(key),result);
        return result;
    }
    void addFiles(Roster& out, const wstring& dir, const std::map<Int,Bytes>& images,
                  const std::function<bool()>& obsolete) {
        Roster files;
        scanFolder(dir,files);
        out.folderMissing=files.folderMissing; out.fileLimit=files.fileLimit;
        std::map<wstring,std::pair<Int,int>> flags;
        std::map<Int,Bytes> links;
        {
            Statement f(db,"SELECT path,stamp,state FROM files");
            while(f.row()) flags.emplace(f.string(0),std::make_pair(f.number(1),int(f.number(2))));
            Statement pairs(db,"SELECT clip,tag FROM matches");
            while(pairs.row()) links.emplace(pairs.number(0),pairs.bytes(1));
        }
        std::multimap<Int,size_t> byTime;
        std::map<Bytes,size_t> byTag;
        vector<std::pair<Int,Bytes>> verified;
        for (size_t i=0;i<out.entries.size();++i) {
            auto& clip=out.entries[i];
            if(!clip.image) continue;
            byTime.emplace(clip.stamp,i);
            auto link=links.find(clip.id);
            if(link!=links.end()) byTag.emplace(link->second,i);
        }
        auto tag=[&](const Entry& file) {
            // The tag identifies a particular path, write time and length. It cannot
            // be used to recover the file name after the history DB is copied.
            auto key=file.key();
            return identity.digest(key.data(),key.size()*sizeof(wchar_t),0xffffffffu);
        };
        for (auto& file:files.entries) {
            if (obsolete && obsolete()) return;
            auto flag=flags.find(file.path);
            if (flag!=flags.end() && flag->second.first==file.fileStamp) {
                if (flag->second.second<0) continue;
                file.star=true;
            }
            ++out.fileCount;
            // Timestamp is only a pre-filter. Never merge distinct pictures on time alone.
            size_t match=SIZE_MAX;
            if (!byTag.empty()) {
                auto cached=byTag.find(tag(file));
                if(cached!=byTag.end() && out.entries[cached->second].path.empty()) match=cached->second;
            }
            auto a=byTime.lower_bound(file.stamp-20*Second);
            for (;match==SIZE_MAX && a!=byTime.end() && a->first<=file.stamp+20*Second;++a) {
                auto& existing=out.entries[a->second];
                if (!existing.path.empty()) continue;
                try {
                    if (fileDigest(file)!=images.at(existing.id)) continue;
                } catch (const Failure&) { break; } // A screenshot can still be in flight.
                match=a->second;
                verified.emplace_back(existing.id,tag(file));
            }
            if(match!=SIZE_MAX) {
                auto& existing=out.entries[match];
                existing.path=move(file.path);
                existing.fileStamp=file.fileStamp;
                existing.star=existing.star||file.star;
            } else out.entries.push_back(move(file));
        }
        if(!verified.empty()) {
            db.transaction([&]{
                for(const auto& p:verified)
                    Statement(db,"INSERT OR REPLACE INTO matches(clip,tag) VALUES(?,?)")
                        .bind(1,p.first).bind(2,p.second).row();
            });
        }
    }
public:
    Pictures& pictures() {
        if(!imaging) imaging=make_unique<Pictures>();
        return *imaging;
    }
    void open(const wstring& dataRoot) {
        require(!dataRoot.empty(),L"找不到本地数据目录");
        require(CreateDirectoryW(dataRoot.c_str(),nullptr) || GetLastError()==ERROR_ALREADY_EXISTS,L"无法创建本地数据目录");
        db.open(join(dataRoot,L"history.sqlite"));
        db.exec("PRAGMA auto_vacuum=FULL; PRAGMA cache_size=-768; PRAGMA secure_delete=ON;"
                "PRAGMA temp_store=MEMORY; PRAGMA journal_mode=DELETE; PRAGMA trusted_schema=OFF; PRAGMA foreign_keys=ON;"
                "CREATE TABLE IF NOT EXISTS config(name TEXT PRIMARY KEY,value BLOB NOT NULL);"
                "CREATE TABLE IF NOT EXISTS clips(id INTEGER PRIMARY KEY AUTOINCREMENT,kind INTEGER NOT NULL,"
                "stamp INTEGER NOT NULL,star INTEGER NOT NULL DEFAULT 0,hash BLOB UNIQUE NOT NULL,"
                "bytes INTEGER NOT NULL,data BLOB NOT NULL);"
                "CREATE INDEX IF NOT EXISTS recent ON clips(star,stamp DESC,id DESC,kind,bytes);"
                "CREATE TABLE IF NOT EXISTS matches(clip INTEGER PRIMARY KEY REFERENCES clips(id) ON DELETE CASCADE,"
                "tag BLOB NOT NULL);"
                "CREATE TABLE IF NOT EXISTS files(path TEXT PRIMARY KEY,stamp INTEGER NOT NULL,state INTEGER NOT NULL);");
        identity.init(db);
    }
    Settings settings() {
        Settings opts;
        Statement q(db,"SELECT name,value FROM config WHERE name!='secret'");
        while(q.row()) {
            const auto k=q.string(0);
            int n=int(q.number(1));
            if (k==L"paused") opts.paused=n!=0;
            if (k==L"text") opts.text=n!=0;
            if (k==L"image") opts.image=n!=0;
            if (k==L"folderEnabled") opts.folderEnabled=n!=0;
            if (k==L"hotkey" && n>=0 && n<4) opts.hotkey=n;
            if (k==L"limit" && (n==50 || n==200 || n==500)) opts.limit=n;
            if (k==L"folder") opts.customFolder=q.string(1);
        }
        return opts;
    }
    void configure(const Settings& opts) {
        db.transaction([&]{
            const char* set="INSERT OR REPLACE INTO config(name,value) VALUES(?,?)";
            auto number=[&](wstring k,Int v){ Statement(db,set).bind(1,k).bind(2,v).row(); };
            number(L"paused",opts.paused); number(L"text",opts.text); number(L"image",opts.image);
            number(L"folderEnabled",opts.folderEnabled); number(L"hotkey",opts.hotkey);
            number(L"limit",opts.limit);
            Statement(db,set).bind(1,wstring(L"folder")).bind(2,opts.customFolder).row();
            prune(opts.limit);
        });
    }
    void add(Capture& item,int limit) {
        const bool image=item.format!=Format::Text;
        Bytes key;
        if(image) {
            auto pic=item.format==Format::Png?pictures().png(item.data):Picture::fromDib(move(item.data));
            if (item.format==Format::Dib) {
                item.data=pictures().encode(pic);
            }
            require(item.data.size()<=EncodedLimit,L"图片超过 16 MB，未收录到剪贴板历史");
            key=digest(pic);
        } else {
            require(!item.data.empty() && item.data.size()<=TextLimit && item.data.size()%2==0,
                    L"文字超过 256 KB 或内容无效，未保存");
            key=identity.digest(item.data.data(),item.data.size());
        }
        auto encrypted=protect(item.data);
        const auto bytes=Int(item.data.size());
        wipe(item.data);
        db.transaction([&]{
            Statement(db,"UPDATE clips SET stamp=? WHERE hash=?").bind(1,item.stamp).bind(2,key).row();
            if (!db.changes()) {
                Statement(db,"INSERT INTO clips(kind,stamp,hash,bytes,data) VALUES(?,?,?,?,?)")
                    .bind(1,Int(image)).bind(2,item.stamp).bind(3,key).bind(4,bytes).bind(5,encrypted).row();
            }
            prune(limit);
        });
        db.exec("PRAGMA shrink_memory");
    }
    Roster list(const Settings& opts, const std::function<bool()>& obsolete={}) {
        Roster out;
        std::map<Int,Bytes> images;
        {
            Statement q(db,"SELECT id,kind,stamp,star,bytes,hash,CASE WHEN kind=0 THEN data END "
                           "FROM clips ORDER BY stamp DESC,id DESC");
            while(q.row()) {
                if (obsolete && obsolete()) return {};
                Entry e;
                e.id=q.number(0); e.image=q.number(1)!=0; e.stamp=q.number(2);
                e.star=q.number(3)!=0; e.size=q.number(4);
                if (!e.image) {
                    try {
                        auto data=protect(q.bytes(6),false);
                        e.text=wideString(data);
                        wipe(data);
                    } catch (const Failure&) { e.damaged=true; }
                } else images.emplace(e.id,q.bytes(5));
                out.entries.push_back(move(e));
            }
        }
        if (opts.folderEnabled) addFiles(out,opts.directory(),images,obsolete);
        std::sort(out.entries.begin(),out.entries.end(),newestFirst);
        return out;
    }
    static Bytes stored(Database& source,Int id) {
        Statement q(source,"SELECT data FROM clips WHERE id=? AND kind=1");
        q.bind(1,id);
        require(q.row(),L"这张图片已被移除，请刷新列表");
        return protect(q.bytes(0),false);
    }
    Bytes stored(Int id) { return stored(db,id); }
    Picture load(const Entry& e,UINT maxW=0,UINT maxH=0) {
        if (e.id) return pictures().png(stored(e.id),maxW,maxH);
        return pictures().file(e.path,maxW,maxH);
    }
    void star(const Entry& e,bool on,int limit) {
        db.transaction([&]{
            if(e.id) {
                if(on) {
                    Statement q(db,"SELECT count(*),coalesce(sum(bytes),0),coalesce(sum(CASE WHEN kind=0 THEN bytes ELSE 0 END),0) FROM clips WHERE star=1");
                    if(q.row()) require(q.number(0)<Stars && q.number(1)+e.size<=ClipBudget &&
                        (e.image || q.number(2)+e.size<=TextBudget),L"剪贴板收藏空间已满，请先取消部分收藏");
                }
                Statement(db,"UPDATE clips SET star=? WHERE id=?").bind(1,Int(on)).bind(2,e.id).row();
                if (!on) prune(limit);
            }
            fileFlag(e,on?1:0);
        });
    }
    void remove(const Entry& e) {
        db.transaction([&]{
            if (e.id) Statement(db,"DELETE FROM clips WHERE id=?").bind(1,e.id).row();
            fileFlag(e,-1);
        });
    }
    void clearRecent() { db.exec("DELETE FROM clips WHERE star=0; PRAGMA shrink_memory"); }
    void restoreHidden() { db.exec("DELETE FROM files WHERE state<0"); }
    void release() {
        imaging.reset();
        db.exec("PRAGMA shrink_memory");
    }
};
} // namespace sj
