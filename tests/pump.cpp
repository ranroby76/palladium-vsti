// Runs the message loop for a while. JUCE cannot restart its own once it has stopped.
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
void pumpEvents(int ms)
{
    for(const auto end=GetTickCount64()+(ULONGLONG)ms;GetTickCount64()<end;)
    {
        MSG m; while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}
        Sleep(1);
    }
}
bool testMouseInUse()
{
    LASTINPUTINFO last{sizeof(last),0};
    return GetLastInputInfo(&last) && GetTickCount()-last.dwTime<20000;
}
#else
#include <chrono>
#include <thread>
namespace juce::detail { bool dispatchNextMessageOnSystemQueue(bool); }
void pumpEvents(int ms)
{
    using Clock=std::chrono::steady_clock;
    for(const auto end=Clock::now()+std::chrono::milliseconds(ms);Clock::now()<end;)
        if(!juce::detail::dispatchNextMessageOnSystemQueue(true)) std::this_thread::sleep_for(std::chrono::milliseconds(1));
}
bool testMouseInUse() {return false;}
#endif
void palladiumMouse(int x,int y,int button);
void testMouse(int x,int y,int button) {palladiumMouse(x,y,button);}
