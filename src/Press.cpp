#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// The Mac has its own version in Press.mm. Positions here are physical screen pixels, as Windows reports them for the cursor.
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
#include <X11/Xlib.h>
#include <dlfcn.h>
#include <cstdint>
#include <type_traits>

// Loaded by name, as JUCE does, so that Palladium also starts where a library is missing. Without
// them nothing is pressed, and the user is asked to move the control by hand.
struct X11
{
    Display* display=nullptr;
    decltype(&XQueryPointer) queryPointer=nullptr;
    decltype(&XTranslateCoordinates) translate=nullptr;
    decltype(&XGetPointerMapping) buttons=nullptr;
    decltype(&XFlush) flush=nullptr;
    int (*move)(Display*,int,int,int,unsigned long)=nullptr;
    int (*press)(Display*,unsigned int,int,unsigned long)=nullptr;
    Window root=0;

    static const X11* get()
    {
        static const X11 x;     // kept until the process ends
        return x.display?&x:nullptr;
    }
private:
    X11()
    {
        void* lib=dlopen("libX11.so.6",RTLD_LAZY);
        void* test=dlopen("libXtst.so.6",RTLD_LAZY);
        if(!lib || !test) return;
        decltype(&XOpenDisplay) open=nullptr;
        decltype(&XDefaultRootWindow) rootOf=nullptr;
        auto find=[](void* from,auto& f,const char* name){f=reinterpret_cast<std::remove_reference_t<decltype(f)>>(dlsym(from,name));return f!=nullptr;};
        if(find(lib,open,"XOpenDisplay") && find(lib,rootOf,"XDefaultRootWindow") && find(lib,queryPointer,"XQueryPointer")
            && find(lib,translate,"XTranslateCoordinates") && find(lib,buttons,"XGetPointerMapping") && find(lib,flush,"XFlush")
            && find(test,move,"XTestFakeMotionEvent") && find(test,press,"XTestFakeButtonEvent"))
            display=open(nullptr);
        if(display) root=rootOf(display);
    }
};
bool palladiumCursor(int& x,int& y)
{
    const auto* x11=X11::get();
    Window a,b; int c,d; unsigned int mask;
    return x11 && x11->queryPointer(x11->display,x11->root,&a,&b,&x,&y,&c,&d,&mask);
}
bool palladiumIsOnTop(void* window,int x,int y)
{
    const auto* x11=X11::get();
    if(!x11 || !window) return false;
    // The window manager may have put a frame around it, and the plugin sits inside it.
    for(Window at=x11->root,next=0;;at=next)
    {
        int a,b;
        if(!x11->translate(x11->display,x11->root,at,x,y,&a,&b,&next) || !next) return false;
        if(next==static_cast<Window>(reinterpret_cast<std::uintptr_t>(window))) return true;
    }
}
bool palladiumFloatAbove(void*,void*) {return true;}    // JUCE tells the window manager
void palladiumMouse(int x,int y,int button)
{
    const auto* x11=X11::get();
    if(!x11) return;
    x11->move(x11->display,-1,x,y,0);
    if(button!=0)
    {
        unsigned char map[32]{};
        unsigned int main=1;
        const int n=x11->buttons(x11->display,map,32);
        for(int i=0;i<n && i<32;++i) if(map[i]==1) main=(unsigned int)i+1;
        x11->press(x11->display,main,button>0,0);
    }
    x11->flush(x11->display);
}
#endif
