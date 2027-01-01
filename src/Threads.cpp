#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <initializer_list>

// Looks for running threads that the DLL started itself. Threads started through the C runtime
// need no check: the runtime holds on to the DLL for them.
static bool hasThreads(HMODULE module)
{
    using Query=LONG(NTAPI*)(HANDLE,int,void*,ULONG,ULONG*);
    static const auto query=reinterpret_cast<Query>(reinterpret_cast<void*>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtQueryInformationThread")));
    if(!query) return false;
    const HANDLE list=CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);
    if(list==INVALID_HANDLE_VALUE) return false;
    bool found=false;
    THREADENTRY32 entry{};
    entry.dwSize=sizeof(entry);
    for(BOOL more=Thread32First(list,&entry);more && !found;more=Thread32Next(list,&entry))
    {
        if(entry.th32OwnerProcessID!=GetCurrentProcessId()) continue;
        const HANDLE thread=OpenThread(THREAD_QUERY_INFORMATION,FALSE,entry.th32ThreadID);
        if(!thread) continue;
        void* start=nullptr;
        HMODULE owner=nullptr;
        constexpr int startAddress=9;       // ThreadQuerySetWin32StartAddress
        if(query(thread,startAddress,&start,sizeof(start),nullptr)>=0 && start)
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               static_cast<LPCWSTR>(start),&owner);
        found=owner==module;
        CloseHandle(thread);
    }
    CloseHandle(list);
    return found;
}
// Looks for Direct3D among the DLLs that a module links to.
static bool usesDirect3D(HMODULE module)
{
    const auto* base=reinterpret_cast<const char*>(module);
    const auto& header=reinterpret_cast<const IMAGE_NT_HEADERS*>(base+reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew)->OptionalHeader;
    auto isDirect3D=[&](DWORD name)
    {
        for(const char* dll:{"d3d11.dll","d3d12.dll","d2d1.dll"}) if(lstrcmpiA(base+name,dll)==0) return true;
        return false;
    };
    if(const auto at=header.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress)
        for(auto* d=reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base+at);d->Name;++d) if(isDirect3D(d->Name)) return true;
    if(const auto at=header.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT].VirtualAddress)
        for(auto* d=reinterpret_cast<const IMAGE_DELAYLOAD_DESCRIPTOR*>(base+at);d->DllNameRVA;++d) if(isDirect3D(d->DllNameRVA)) return true;
    return false;
}
void* palladiumHoldModule(const wchar_t* path)
{
    HMODULE module=nullptr;
    GetModuleHandleExW(0,path,&module);
    return module;
}
// Unloads the DLL unless that could freeze the host. No thread can finish while Windows unloads a
// DLL. Omnisphere waits for its worker threads just then, and plugins that draw with Direct3D
// release their graphics device, which waits for the threads of the driver. These stay in memory.
// The others are unloaded, because some of them, such as Ziggi, cannot start twice without it.
void palladiumLetGo(void* module)
{
    const auto m=static_cast<HMODULE>(module);
    if(m && !usesDirect3D(m) && !hasThreads(m)) FreeLibrary(m);
}
#else
void* palladiumHoldModule(const wchar_t*) {return nullptr;}
void palladiumLetGo(void*) {}
#endif
