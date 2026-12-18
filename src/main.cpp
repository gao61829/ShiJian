#include "app.hpp"
using namespace sj;

int WINAPI wWinMain(HINSTANCE,HINSTANCE,LPWSTR args,int) {
    UniqueHandle instance(CreateMutexW(nullptr,FALSE,L"Local\\ShiJian.Clipboard.v1"));
    if(instance.h && GetLastError()==ERROR_ALREADY_EXISTS) {
        for(int i=0;i<20;++i) {
            HWND existing=FindWindowW(WindowClass,nullptr);
            if(existing) {
                DWORD id=0;
                GetWindowThreadProcessId(existing,&id);
                AllowSetForegroundWindow(id);
                PostMessageW(existing,WM_REOPEN,0,0);
                break;
            }
            Sleep(50);
        }
        return 0;
    }
    ComApartment com;
    GdiSession gdi;
    App app;
    try {
        require(gdi.token!=0,L"无法初始化 Windows 图形界面");
        auto root=folder(FOLDERID_LocalAppData);
        require(!root.empty(),L"无法访问本地应用数据文件夹");
        app.start(join(root,L"ShiJian"),_wcsicmp(args,L"--tray")==0);
        return app.loop();
    } catch(const Failure& f) {
        MessageBoxW(nullptr,f.what.c_str(),AppName,MB_ICONERROR);
    } catch(...) { MessageBoxW(nullptr,L"启动失败，请检查系统资源",AppName,MB_ICONERROR); }
    app.shutdown();
    return 1;
}
