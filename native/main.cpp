#include "Application.h"
#include <shellapi.h>
#include <string>

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int show){
 HANDLE singleton=nullptr;
 const HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
 if(FAILED(com)){MessageBoxW(nullptr,L"COM initialization failed.",L"PulseView",MB_ICONERROR);return 1;}
 int result=1;
 try{
  singleton=CreateMutexW(nullptr,FALSE,L"Local\\PulseView.SingleWriter.1");
  if(!singleton)throw std::runtime_error("Cannot create the single-instance lock.");
  if(GetLastError()==ERROR_ALREADY_EXISTS){auto h=FindWindowW(L"PulseView.MainWindow.1",nullptr);if(h){ShowWindow(h,SW_RESTORE);SetForegroundWindow(h);}CloseHandle(singleton);CoUninitialize();return 0;}
  int argc=0;auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);bool safe=false;for(int i=1;argv&&i<argc;++i)if(std::wstring(argv[i])==L"--safe-mode")safe=true;if(argv)LocalFree(argv);
  bool restart=false;
  {pulse::Application app(safe);result=app.Run(instance,show);restart=app.RestartRequested();}
  if(restart && result==0){
   std::wstring exe(32768,L'\0');
   const DWORD length=GetModuleFileNameW(nullptr,exe.data(),static_cast<DWORD>(exe.size()));
   if(!length || length>=exe.size())throw std::runtime_error("Cannot locate PulseView for restart.");
   exe.resize(length);
   // Release the single-writer lock only after the old host and worker have shut down.
   CloseHandle(singleton);singleton=nullptr;
   STARTUPINFOW startup{};startup.cb=sizeof(startup);
   PROCESS_INFORMATION child{};
   if(!CreateProcessW(exe.c_str(),nullptr,nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&child))
    throw std::runtime_error("Could not restart PulseView. Your session was saved. Reopen PulseView manually.");
   CloseHandle(child.hThread);CloseHandle(child.hProcess);
  }
 }catch(const std::exception&e){pulse::Log(e.what());MessageBoxW(nullptr,pulse::Wide(e.what()).c_str(),L"PulseView — startup error",MB_OK|MB_ICONERROR);}
 if(singleton)CloseHandle(singleton);CoUninitialize();return result;
}
