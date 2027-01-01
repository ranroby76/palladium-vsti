#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// Positions here are physical screen pixels, as Windows reports them for the cursor.
bool palladiumCursor(int& x,int& y)
{
    POINT p{};
    if(!GetCursorPos(&p)) return false;
    x=p.x; y=p.y;
    return true;
}
bool palladiumIsOnTop(void* window,int x,int y)
{
    const HWND hit=WindowFromPoint({x,y});
    return hit && window && GetAncestor(hit,GA_ROOT)==static_cast<HWND>(window);
}
// Keeps `window` above the host window that contains `component`, also after the host has moved
// its editor to another window. False if `window` was destroyed along with its previous owner.
bool palladiumFloatAbove(void* window,void* component)
{
    const HWND w=static_cast<HWND>(window), root=GetAncestor(static_cast<HWND>(component),GA_ROOT);
    if(!IsWindow(w)) return false;
    if(root && root!=w && GetWindow(w,GW_OWNER)!=root)
        SetWindowLongPtrW(w,GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(root));
    return true;
}
// Moves the real cursor and presses (1) or releases (-1) the main button there. Real input is
// used because many plugin editors ignore mouse messages that are only posted to them.
void palladiumMouse(int x,int y,int button)
{
    const int left=GetSystemMetrics(SM_XVIRTUALSCREEN), top=GetSystemMetrics(SM_YVIRTUALSCREEN);
    const double w=GetSystemMetrics(SM_CXVIRTUALSCREEN), h=GetSystemMetrics(SM_CYVIRTUALSCREEN);
    const bool swapped=GetSystemMetrics(SM_SWAPBUTTON)!=0;
    INPUT in{};
    in.type=INPUT_MOUSE;
    in.mi.dx=static_cast<LONG>((x-left+.5)*65536/w);
    in.mi.dy=static_cast<LONG>((y-top+.5)*65536/h);
    in.mi.dwFlags=MOUSEEVENTF_MOVE|MOUSEEVENTF_ABSOLUTE|MOUSEEVENTF_VIRTUALDESK;
    if(button>0) in.mi.dwFlags|=swapped?MOUSEEVENTF_RIGHTDOWN:MOUSEEVENTF_LEFTDOWN;
    if(button<0) in.mi.dwFlags|=swapped?MOUSEEVENTF_RIGHTUP:MOUSEEVENTF_LEFTUP;
    SendInput(1,&in,sizeof(in));
}
#else
bool palladiumCursor(int&,int&) {return false;}
bool palladiumIsOnTop(void*,int,int) {return false;}
bool palladiumFloatAbove(void*,void*) {return true;}
void palladiumMouse(int,int,int) {}
#endif
