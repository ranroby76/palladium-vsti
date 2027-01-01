// Drags LINK from Palladium onto a real plugin editor with the REAL MOUSE. Do not touch the mouse.
// Arguments: slot index and the .vst3 file, then optionally: go (even if the computer is in use),
// a PNG file for a picture of the editor, and x y of the one place to drop on. Palladium sits in a plain Win32 window, as in a DAW.
#include "../src/Palladium.cpp"
#include <windows.h>
static void finish(int code){fflush(stdout);TerminateProcess(GetCurrentProcess(),(UINT)code);}
static void pump(int ms)
{
    const auto end=GetTickCount64()+(ULONGLONG)ms; MSG m;
    while(GetTickCount64()<end){while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);} Sleep(1);}
}
static POINT physical(HWND w,Component& top,Point<int> p)     // `p` is inside `top`, whose window is `w`
{
    RECT r; GetClientRect(w,&r); const double s=(double)r.right/top.getWidth();
    POINT q{roundToInt(p.x*s),roundToInt(p.y*s)}; ClientToScreen(w,&q); return q;
}
// A drop on a drop-down list opens it and waits for a choice. Nobody is here to choose.
static DWORD WINAPI closeMenus(void* thread)
{
    for(int open=0;;Sleep(200))
    {
        GUITHREADINFO info{}; info.cbSize=sizeof(info);
        open=GetGUIThreadInfo((DWORD)(size_t)thread,&info) && (info.flags&GUI_INMENUMODE)?open+1:0;
        if(open>4) PostMessageW(info.hwndMenuOwner,WM_CANCELMODE,0,0);
    }
}
static RECT inside(HWND w){RECT r; GetClientRect(w,&r); POINT p{0,0}; ClientToScreen(w,&p); OffsetRect(&r,p.x,p.y); return r;}
// From the screen, because editors drawn by the graphics card look empty otherwise.
static Image photograph(RECT r,int width,int height)
{
    const int w=r.right-r.left, h=r.bottom-r.top;
    HDC screen=GetDC(nullptr), memory=CreateCompatibleDC(screen);
    HBITMAP bitmap=CreateCompatibleBitmap(screen,w,h); auto old=SelectObject(memory,bitmap);
    BitBlt(memory,0,0,w,h,screen,r.left,r.top,SRCCOPY); SelectObject(memory,old);
    BITMAPINFO info{}; info.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB,0,0,0,0,0};
    std::vector<uint32> pixels((size_t)(w*h)); GetDIBits(memory,bitmap,0,(UINT)h,pixels.data(),&info,DIB_RGB_COLORS);
    DeleteObject(bitmap); DeleteDC(memory); ReleaseDC(nullptr,screen);
    Image image(Image::RGB,w,h,false);
    for(int y=0;y<h;++y) for(int x=0;x<w;++x) image.setPixelAt(x,y,Colour(pixels[(size_t)(y*w+x)]|0xff000000));
    return image.rescaled(width,height);
}
int main(int argc,char** argv)
{
    if(argc<3){puts("usage: palladium_drag <slot> <file.vst3>");return 99;}
    setvbuf(stdout,nullptr,_IONBF,0);
    LASTINPUTINFO idle{sizeof(idle),0}; GetLastInputInfo(&idle);
    if(argc<4 && GetTickCount()-idle.dwTime<20000){puts("SKIPPED: the computer is in use");return 77;}
    ScopedJuceInitialiser_GUI init;
    CrashGuard::folder=File::getSpecialLocation(File::tempDirectory).getChildFile("palladium-test-"+Uuid().toString());
    WindowSize::save(50);
    Rack r; r.prepareToPlay(48000,512); const int slot=atoi(argv[1]);
    if(!r.load(slot,String(CharPointer_UTF8(argv[2])))){puts(r.status.toRawUTF8());finish(1);}
    auto plugin=r.slots[slot].plugin;

    CreateThread(nullptr,0,closeMenus,(void*)(size_t)GetCurrentThreadId(),0,nullptr);
    WNDCLASSW c{}; c.lpfnWndProc=DefWindowProcW; c.lpszClassName=L"PalladiumTestHost"; c.hInstance=GetModuleHandleW(nullptr); RegisterClassW(&c);
    HWND host=CreateWindowExW(0,c.lpszClassName,L"Palladium drag test",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN|WS_VISIBLE,10,10,900,560,nullptr,nullptr,c.hInstance,nullptr);
    std::unique_ptr<AudioProcessorEditor> ui(r.createEditor());
    ui->setTopLeftPosition(0,0); ui->addToDesktop(0,host); ui->setVisible(true);
    auto& panel=static_cast<PalladiumEditor&>(*ui).panel; pump(300);
    panel.windows[slot]=std::make_unique<Window>(plugin,&panel);
    auto& window=*panel.windows[slot]; window.setTopLeftPosition(420,60); pump(1500);
    auto* editor=dynamic_cast<AudioProcessorEditor*>(window.getContentComponent());
    HWND top=(HWND)window.getPeer()->getNativeHandle(), inner=(HWND)ui->getPeer()->getNativeHandle();
    SetForegroundWindow(host); pump(200);

    const auto tab=physical(inner,*ui,ui->getLocalPoint(&panel,Panel::tab(0).getCentre()));
    RECT area; GetWindowRect(host,&area); const POINT overlap{area.right-60,area.top+200};
    auto above=[&]{return palladiumIsOnTop(top,overlap.x,overlap.y);};
    if(!palladiumIsOnTop(host,tab.x,tab.y)){puts("SKIPPED: the test window is covered");finish(77);}
    int failures=0; auto check=[&](bool ok,const char* what){printf("  %s  %s\n",ok?"ok  ":"FAIL",what);failures+=!ok;};
    check(above(),"the plugin window opens above the host");
    palladiumMouse(tab.x,tab.y,0); pump(60); palladiumMouse(tab.x,tab.y,1); pump(300);
    check(above(),"it stays there while LINK is pressed"); check(panel.drag==2,"LINK is being dragged");

    // Try places across the editor until one belongs to a control. The first drop is the end of this drag.
    std::vector<Point<int>> spots; const int w=editor->getWidth(), h=editor->getHeight();
    for(int y=30;y<h-10;y+=44) for(int x=30;x<w-10;x+=44) spots.push_back({x,y});
    Random dice(7); for(int i=(int)spots.size();--i>0;) std::swap(spots[(size_t)i],spots[(size_t)dice.nextInt(i+1)]);
    if(argc>4)
    {
        FileOutputStream f{File{String{CharPointer_UTF8(argv[4])}}}; f.setPosition(0); f.truncate();
        PNGImageFormat().writeImageToStream(photograph(inside(top),editor->getWidth(),editor->getHeight()),f);
    }
    if(argc>6) spots={{atoi(argv[5]),atoi(argv[6])}};
    const auto started=GetTickCount64(); int tries=0; bool dragging=true,shown=false;
    std::vector<float> before;
    for(auto spot:spots)
    {
        if(GetTickCount64()-started>18000) break;
        const auto q=physical(top,window,window.getLocalPoint(editor,spot));
        if(q.x>=GetSystemMetrics(SM_CXSCREEN)-4 || q.y>=GetSystemMetrics(SM_CYSCREEN)-50) continue;
        if(!dragging)
        {
            if(!palladiumIsOnTop(host,tab.x,tab.y)){puts("  the LINK tab is covered");break;}
            palladiumMouse(tab.x,tab.y,1); pump(30);
        }
        palladiumMouse((tab.x+q.x)/2,(tab.y+q.y)/2,0); pump(30); palladiumMouse(q.x,q.y,0); pump(40);
        if(!shown && panel.ghost && panel.ghost->isShowing())
        {
            shown=panel.ghost->getScreenBounds().getCentre().getDistanceFrom(window.getLocalPoint(editor,spot)+window.getScreenPosition())<=3;
            if(argc>4){pump(100); FileOutputStream f{File{String{CharPointer_UTF8(argv[4])}+".ghost.png"}}; f.setPosition(0); f.truncate();
                PNGImageFormat().writeImageToStream(photograph(inside(host),900,560),f);}
        }
        before.clear(); for(auto* p:plugin->getParameters()) before.push_back(p->getValue());
        palladiumMouse(q.x,q.y,-1); dragging=false; ++tries;
        for(int i=0;i<60 && (i<3 || panel.touch.isBusy());++i) pump(20);
        pump(80);
        if(!r.linksOf(slot).empty()) break;
        panel.touch.cancel(); panel.learn.stop();
        if(HWND menu=GetForegroundWindow();menu!=top && menu!=host){keybd_event(VK_ESCAPE,0,0,0);keybd_event(VK_ESCAPE,0,KEYEVENTF_KEYUP,0);pump(60);}
    }
    check(shown,"a copy of the knob follows the mouse over the plugin"); check(above(),"the plugin window is still on top");
    const auto links=r.linksOf(slot);
    printf("  status: %s\n",r.status.toRawUTF8());
    printf("  drops until a control was hit: %d\n",tries);
    check(links.size()==1 && links[0].knob==2,"a dropped LINK connects to the control");
    if(!links.empty())
    {
        auto* p=plugin->getParameters()[links[0].param]; pump(200);
        printf("  linked to '%s', value %.4f before and %.4f after\n",p->getName(40).toRawUTF8(),before[(size_t)links[0].param],p->getValue());
        check(std::abs(p->getValue()-before[(size_t)links[0].param])<.002f,"the control returns to its value");
        if(slot%4==0){        // an effect only runs below an instrument
        AudioBuffer<float> b(2,512); MidiBuffer m; r.controls[2]->setValueNotifyingHost(.61f); for(int i=0;i<20;++i) r.processBlock(b,m);
        check(std::abs(p->getValue()-.61f)<.02f,"the macro moves it");}
    }
    ui.reset(); r.replace(slot,{}); plugin.reset(); pump(100); DestroyWindow(host);
    CrashGuard::folder.deleteRecursively();
    printf("%s\n",failures?"FAILED":"PASSED"); finish(failures);
}
