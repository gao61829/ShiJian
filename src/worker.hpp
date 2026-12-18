#pragma once
#include "history.hpp"
#include <process.h>

namespace sj {
constexpr UINT WM_DELIVERY=WM_APP+41;
using Callback=std::function<void()>;
using Work=std::function<void(History&)>;
enum class Job { Write, Refresh, Preview, Thumbnail, Copy };
class Worker {
    struct Task { Job job; Work run; size_t bytes; };
    struct Lock {
        SRWLOCK* lock;
        explicit Lock(SRWLOCK& l) : lock(&l) { AcquireSRWLockExclusive(lock); }
        ~Lock() { ReleaseSRWLockExclusive(lock); }
    };
    SRWLOCK guard=SRWLOCK_INIT;
    std::deque<Task> tasks;
    std::deque<Callback> replies;
    UniqueHandle signal{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
    UniqueHandle worker;
    HWND target=nullptr;
    bool stopping=false;
    size_t pending=0;
    wstring root;
    std::function<void(Settings)> started;
    std::function<void(Job,wstring)> error;

    static unsigned __stdcall runThread(void* p) {
        static_cast<Worker*>(p)->loop();
        return 0;
    }
    void report(Job kind,const wstring& why) {
        deliver([this,kind,why]{error(kind,why);});
    }
    void loop() {
        ComApartment com(COINIT_MULTITHREADED);
        History history;
        try {
            check(com.status,L"后台图像服务启动失败");
            history.open(root);
            auto settings=history.settings();
            deliver([this,settings]{started(settings);});
        } catch (const Failure& e) { report(Job::Write,e.what); return; }
          catch (...) { report(Job::Write,L"无法初始化本地存储"); return; }
        for (;;) {
            Task t{};
            {
                Lock l(guard);
                if (!tasks.empty()) { t=move(tasks.front()); tasks.pop_front(); }
                else if (stopping) return;
            }
            if (!t.run) {
                if (WaitForSingleObject(signal.h,INFINITE)!=WAIT_OBJECT_0) return;
                continue;
            }
            try { t.run(history); }
            catch (const Failure& e) { report(t.job,e.what); }
            catch (...) { report(t.job,L"内存不足或数据格式无效，请重试"); }
            if (t.bytes) { Lock l(guard); pending-=t.bytes; }
        }
    }
    static int priority(Job j) {
        if (j==Job::Thumbnail) return 3;
        if (j==Job::Preview) return 2;
        if (j==Job::Refresh) return 1;
        return 0;
    }
    void clearLocked(bool allVisuals) {
        tasks.erase(std::remove_if(tasks.begin(),tasks.end(),[&](const Task& t){
            return allVisuals ? priority(t.job)>0 : t.job==Job::Thumbnail;
        }),tasks.end());
    }
public:
    Worker()=default;
    Worker(const Worker&)=delete;
    ~Worker(){ stop(); }
    void start(HWND hwnd,const wstring& path,std::function<void(Settings)> onStart,
               std::function<void(Job,wstring)> onError) {
        target=hwnd; root=path; started=move(onStart); error=move(onError);
        require(signal.h!=nullptr,L"无法创建后台任务通知");
        worker.h=(HANDLE)_beginthreadex(nullptr,0,runThread,this,0,nullptr);
        require(worker.h!=nullptr,L"后台线程启动失败");
    }
    void deliver(Callback f) {
        Lock l(guard);
        if(stopping) return;
        replies.push_back(move(f));
        // Only a wake-up crosses the window boundary. Callbacks never come from message data.
        if(!PostMessageW(target,WM_DELIVERY,0,0)) replies.pop_back();
    }
    Callback take() {
        Lock l(guard);
        if(replies.empty()) return {};
        Callback result=move(replies.front());
        replies.pop_front();
        return result;
    }
    bool submit(Job job,Work work,size_t charge=0) {
        Lock l(guard);
        if(stopping || charge+pending>RawLimit+EncodedLimit || tasks.size()>128) return false;
        if (job==Job::Refresh || job==Job::Preview) {
            tasks.erase(std::remove_if(tasks.begin(),tasks.end(),[&](const Task& t){
                return t.job==job;
            }),tasks.end());
        }
        auto i=std::find_if(tasks.begin(),tasks.end(),[&](const Task& t){return priority(t.job)>priority(job);});
        tasks.insert(i,Task{job,move(work),charge});
        pending+=charge;
        SetEvent(signal.h);
        return true;
    }
    void cancelViews(bool allVisuals) { Lock l(guard); clearLocked(allVisuals); }
    void stop() {
        if(!worker.h) return;
        {
            Lock l(guard);
            stopping=true;
            clearLocked(true); // Finish pending mutations before exit.
            SetEvent(signal.h);
        }
        WaitForSingleObject(worker.h,INFINITE);
        CloseHandle(worker.h); worker.h=nullptr;
        replies.clear();
    }
};
} // namespace sj
