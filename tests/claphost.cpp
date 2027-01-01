// Runs the BUILT Palladium.clap the way a DAW does: lists it, plays it, saves and reopens a
// project, moves a macro with automation and opens the window.
// Arguments: <Palladium.clap> <instrument.vst3> [folder for a picture of the window]
#include "../src/Palladium.cpp"
#include <clap/clap.h>
static int failures=0;
static void check(bool ok,const String& what){printf("  %s  %s\n",ok?"ok  ":"FAIL",what.toRawUTF8());failures+=!ok;}
void pumpEvents(int ms);

struct Host
{
    clap_host_t host{};
    const clap_plugin_t* plugin=nullptr;
    std::atomic<bool> restart{false},callback{false};
    bool inAudio=false, active=false;
    int dirty=0, misused=0, rescans=0; uint32_t latency=0, wantW=0, wantH=0;
    std::vector<clap_id> timers; clap_id nextTimer=1;
    static Host& of(const clap_host_t* h){return *static_cast<Host*>(h->host_data);}
    template<typename T> const T* ext(const char* id){return static_cast<const T*>(plugin->get_extension(plugin,id));}

    explicit Host(const clap_plugin_factory_t& factory)
    {
        host.clap_version=CLAP_VERSION; host.host_data=this; host.name="Palladium test"; host.vendor="Fanan"; host.url=""; host.version="1";
        host.request_restart=[](const clap_host_t* h){of(h).restart=true;};
        host.request_process=[](const clap_host_t*){};
        host.request_callback=[](const clap_host_t* h){of(h).callback=true;};
        host.get_extension=[](const clap_host_t*,const char* id)->const void*
        {
            static const clap_host_thread_check_t threads{[](const clap_host_t* h){return !of(h).inAudio;},[](const clap_host_t* h){return of(h).inAudio;}};
            static const clap_host_latency_t latencies{[](const clap_host_t* h){auto& o=of(h); o.latency=o.ext<clap_plugin_latency_t>(CLAP_EXT_LATENCY)->get(o.plugin);}};
            static const clap_host_state_t states{[](const clap_host_t* h){++of(h).dirty;}};
            static const clap_host_params_t params{[](const clap_host_t* h,clap_param_rescan_flags){++of(h).rescans;},[](const clap_host_t*,clap_id,clap_param_clear_flags){},[](const clap_host_t*){}};
            static const clap_host_timer_support_t timer{
                [](const clap_host_t* h,uint32_t,clap_id* t){of(h).timers.push_back(*t=of(h).nextTimer++);return true;},
                [](const clap_host_t* h,clap_id t){std::erase(of(h).timers,t);return true;}};
            static const clap_host_gui_t gui{[](const clap_host_t*){},[](const clap_host_t* h,uint32_t w,uint32_t t){of(h).wantW=w;of(h).wantH=t;return true;},
                [](const clap_host_t*){return true;},[](const clap_host_t*){return true;},[](const clap_host_t*,bool){}};
            const String n(id);
            if(n==CLAP_EXT_THREAD_CHECK) return &threads;
            if(n==CLAP_EXT_LATENCY) return &latencies;
            if(n==CLAP_EXT_STATE) return &states;
            if(n==CLAP_EXT_PARAMS) return &params;
            if(n==CLAP_EXT_TIMER_SUPPORT) return &timer;
            if(n==CLAP_EXT_GUI) return &gui;
            return nullptr;
        };
        plugin=factory.create_plugin(&factory,&host,"com.fanan.palladium");
        if(plugin && !plugin->init(plugin)) plugin=nullptr;
    }
    ~Host(){if(!plugin)return; stop(); plugin->destroy(plugin);}
    void start(){if(active)return; plugin->activate(plugin,48000,1,512); latency=ext<clap_plugin_latency_t>(CLAP_EXT_LATENCY)->get(plugin); inAudio=true; plugin->start_processing(plugin); inAudio=false; active=true;}
    void stop(){if(!active)return; inAudio=true; plugin->stop_processing(plugin); inAudio=false; plugin->deactivate(plugin); active=false;}
    // What a DAW's main thread does between blocks.
    void idle(int ms)
    {
        for(const auto end=Time::getMillisecondCounter()+(uint32)ms;Time::getMillisecondCounter()<end;)
        {
            pumpEvents(5);
            for(auto t:std::vector<clap_id>(timers)) ext<clap_plugin_timer_support_t>(CLAP_EXT_TIMER_SUPPORT)->on_timer(plugin,t);
            if(callback.exchange(false)) plugin->on_main_thread(plugin);
            if(restart.exchange(false) && active){stop();start();}
        }
    }
    float play(int count,std::vector<clap_event_header_t*> send={})
    {
        float left[512],right[512],*channels[2]={left,right}; float peak=0;
        for(int i=0;i<count;++i)
        {
            std::fill_n(left,512,0.f); std::fill_n(right,512,0.f);
            clap_audio_buffer_t out{}; out.data32=channels; out.channel_count=2;
            clap_input_events_t in{&send,[](const clap_input_events_t* l){return (uint32_t)static_cast<std::vector<clap_event_header_t*>*>(l->ctx)->size();},
                [](const clap_input_events_t* l,uint32_t n)->const clap_event_header_t*{return (*static_cast<std::vector<clap_event_header_t*>*>(l->ctx))[n];}};
            clap_output_events_t sink{nullptr,[](const clap_output_events_t*,const clap_event_header_t*){return true;}};
            clap_process_t p{}; p.steady_time=-1; p.frames_count=512; p.audio_outputs=&out; p.audio_outputs_count=1; p.in_events=&in; p.out_events=&sink;
            inAudio=true; const auto status=plugin->process(plugin,&p); inAudio=false; send.clear();
            if(status==CLAP_PROCESS_ERROR) ++misused;
            for(int t=0;t<512;++t) peak=jmax(peak,std::abs(left[t]),std::abs(right[t]));
        }
        return peak;
    }
    float playNote()
    {
        clap_event_note_t n{}; n.header={sizeof(n),0,CLAP_CORE_EVENT_SPACE_ID,CLAP_EVENT_NOTE_ON,0}; n.note_id=-1; n.key=60; n.velocity=.9;
        const float peak=play(40,{&n.header}); n.header.type=CLAP_EVENT_NOTE_OFF; play(4,{&n.header}); return peak;
    }
    MemoryBlock save()
    {
        MemoryBlock d; clap_ostream_t s{&d,[](const clap_ostream_t* o,const void* p,uint64_t n)->int64_t{n=jmin<uint64_t>(n,1000);static_cast<MemoryBlock*>(o->ctx)->append(p,(size_t)n);return (int64_t)n;}};
        return ext<clap_plugin_state_t>(CLAP_EXT_STATE)->save(plugin,&s)?d:MemoryBlock();
    }
    bool load(const MemoryBlock& d)
    {
        MemoryInputStream m(d,false); clap_istream_t s{&m,[](const clap_istream_t* i,void* p,uint64_t n)->int64_t{return static_cast<MemoryInputStream*>(i->ctx)->read(p,(int)jmin<uint64_t>(n,1000));}};
        return ext<clap_plugin_state_t>(CLAP_EXT_STATE)->load(plugin,&s);
    }
    clap_param_info_t param(const String& name)
    {
        auto* p=ext<clap_plugin_params_t>(CLAP_EXT_PARAMS); clap_param_info_t i{};
        for(uint32_t n=0;n<p->count(plugin);++n) if(p->get_info(plugin,n,&i) && name==i.name) return i;
        return {CLAP_INVALID_ID};
    }
};
static String slots(const MemoryBlock& d)
{
    auto x=AudioProcessor::getXmlFromBinary(d.getData(),(int)d.getSize()); String s;
    if(x) for(auto* e:x->getChildWithTagNameIterator("slot"))
    {
        s<<e->getStringAttribute("index")<<"="<<(e->getChildByName("PLUGIN")?e->getChildByName("PLUGIN")->getStringAttribute("name"):"?");
        for(auto* l:e->getChildWithTagNameIterator("link")) s<<" link "<<l->getStringAttribute("k")<<">"<<l->getStringAttribute("id");
        s<<"; ";
    }
    return s;
}
// The controls inside the plugin of the first slot, as stored in a project. Call this only while no
// Palladium.clap is running: some plugins cannot be used by two hosts at once.
static std::vector<float> inside(const MemoryBlock& d)
{
    Rack r; r.setStateInformation(d.getData(),(int)d.getSize()); pumpEvents(1000); std::vector<float> v;
    if(auto p=r.slots[0].plugin) for(auto* a:p->getParameters()) v.push_back(a->getValue());
    return v;
}
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
static void picture(void* window,const File& f)
{
    RECT r; GetClientRect((HWND)window,&r); HDC s=GetDC((HWND)window),m=CreateCompatibleDC(s); HBITMAP b=CreateCompatibleBitmap(s,r.right,r.bottom); SelectObject(m,b);
    PrintWindow((HWND)window,m,PW_CLIENTONLY|2);
    BITMAPINFO i{}; i.bmiHeader={sizeof(BITMAPINFOHEADER),r.right,-r.bottom,1,32,BI_RGB}; std::vector<uint32> px((size_t)(r.right*r.bottom)); GetDIBits(m,b,0,(UINT)r.bottom,px.data(),&i,DIB_RGB_COLORS);
    Image image(Image::RGB,r.right,r.bottom,true); for(int y=0;y<r.bottom;++y) for(int x=0;x<r.right;++x) image.setPixelAt(x,y,Colour(px[(size_t)(y*r.right+x)]|0xff000000));
    DeleteDC(m); DeleteObject(b); ReleaseDC((HWND)window,s); f.deleteFile(); FileOutputStream o(f); PNGImageFormat().writeImageToStream(image,o);
}
#endif
int main(int argc,char** argv)
{
    if(argc<3){puts("usage: palladium_claphost <Palladium.clap> <instrument.vst3> [folder]");return 99;}
    setvbuf(stdout,nullptr,_IONBF,0);
    const File file(File::getCurrentWorkingDirectory().getChildFile(String{CharPointer_UTF8(argv[1])})); const String instrument{CharPointer_UTF8(argv[2])};
    {
    ScopedJuceInitialiser_GUI init;
    CrashGuard::folder=File::getSpecialLocation(File::tempDirectory).getChildFile("palladium-test-"+Uuid().toString());
   #if JUCE_MAC
    const auto binary=file.getChildFile("Contents/MacOS/Palladium");
   #else
    const auto binary=file;
   #endif
    DynamicLibrary library; if(!library.open(binary.getFullPathName())){printf("FAILED: cannot open %s\n",binary.getFullPathName().toRawUTF8());return 1;}
    auto* entry=static_cast<const clap_plugin_entry_t*>(library.getFunction("clap_entry"));
    if(!entry || !entry->init(file.getFullPathName().toRawUTF8())){puts("FAILED: no CLAP entry");return 1;}
    auto& factory=*static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    auto* d=factory.get_plugin_descriptor(&factory,0);
    check(factory.get_plugin_count(&factory)==1 && String(d->id)=="com.fanan.palladium" && String(d->name)=="Palladium" && String(d->vendor)=="Fanan" && String(d->features[0])==CLAP_PLUGIN_FEATURE_INSTRUMENT,
        "listed as "+String(d->name)+" "+d->version+" by "+d->vendor+", an instrument");

    MemoryBlock project;     // an instrument with its second control changed and its first linked to Macro 1
    {
        Rack r; r.prepareToPlay(48000,512); r.load(0,instrument); if(!r.slots[0].plugin){puts(r.status.toRawUTF8());return 1;}
        r.slots[0].plugin->getParameters()[1]->setValue(.37f); r.setLinks(0,{{2,0,0,0,1,0}});
        r.controls[0]->setValueNotifyingHost(.25f); r.level[0]->setValueNotifyingHost(.8f); r.getStateInformation(project);
    }
    // Other instruments may be silent without samples, or move their controls in steps.
    const bool known=instrument.contains("Palladium Fixture"); MemoryBlock saved,again;
    {
        Host h(factory); check(h.plugin!=nullptr,"it starts"); if(!h.plugin) return 1;
        clap_audio_port_info_t port{}; auto* ports=h.ext<clap_plugin_audio_ports_t>(CLAP_EXT_AUDIO_PORTS); auto* notes=h.ext<clap_plugin_note_ports_t>(CLAP_EXT_NOTE_PORTS);
        check(ports && ports->count(h.plugin,true)==0 && ports->count(h.plugin,false)==1 && ports->get(h.plugin,0,false,&port) && port.channel_count==2 && notes && notes->count(h.plugin,true)==1,"stereo output and a note input");
        check(h.param("Macro 1").id!=CLAP_INVALID_ID && h.param("X").id!=CLAP_INVALID_ID && h.param("Slot A Level").id!=CLAP_INVALID_ID,"the DAW sees the pad, macros and levels as parameters");
        h.start(); h.idle(100); check(h.play(5)==0 && slots(h.save()).isEmpty(),"a new Palladium is empty and silent");
        h.stop(); check(h.load(project),"a project loads"); h.idle(500); h.start(); h.idle(500);
        const float peak=h.playNote(); if(known) check(peak>.01f,"its instrument is heard");
        if(known) check(h.latency==64 && h.ext<clap_plugin_latency_t>(CLAP_EXT_LATENCY)->get(h.plugin)==64,"the DAW is told the instrument's delay: "+String(h.latency));
        // Automation of a macro reaches the linked control of the hosted plugin.
        const auto macro=h.param("Macro 1"); clap_event_param_value_t v{}; v.header={sizeof(v),0,CLAP_CORE_EVENT_SPACE_ID,CLAP_EVENT_PARAM_VALUE,0}; v.param_id=macro.id; v.cookie=macro.cookie; v.note_id=-1; v.port_index=-1; v.channel=-1; v.key=-1; v.value=macro.max_value*.75;
        h.dirty=0; h.play(1,{&v.header}); h.play(20); h.idle(1300); saved=h.save();
        check(slots(saved)==slots(project) && slots(saved).isNotEmpty(),"saved: "+slots(saved));
        check(h.misused==0,"no errors while playing");
    }
    {
        Host h(factory); check(h.load(saved),"the project reopens"); h.start(); h.idle(1300);
        again=h.save(); double value=0; h.ext<clap_plugin_params_t>(CLAP_EXT_PARAMS)->get_value(h.plugin,h.param("Macro 1").id,&value);
        check(slots(again)==slots(saved) && std::abs(value/h.param("Macro 1").max_value-.75)<1e-3,"plugins, links and macros are the same");
        const float peak=h.playNote(); if(known) check(peak>.01f,"and it is heard");

        // The window, inside one of the DAW's.
        auto* gui=h.ext<clap_plugin_gui_t>(CLAP_EXT_GUI); clap_window_t w{};
       #if JUCE_WINDOWS
        w.api=CLAP_WINDOW_API_WIN32;
       #elif JUCE_MAC
        w.api=CLAP_WINDOW_API_COCOA;
       #else
        w.api=CLAP_WINDOW_API_X11;
       #endif
        check(gui && gui->is_api_supported(h.plugin,w.api,false) && gui->create(h.plugin,w.api,false),"the window is made");
        // Windows and Linux DAWs count in real pixels and say how large the screen's scaling is.
       #if JUCE_MAC
        const double scale=1;
       #else
        const double scale=Desktop::getInstance().getDisplays().getPrimaryDisplay()->scale; uint32_t plain=0,x=0; gui->get_size(h.plugin,&plain,&x);
        gui->set_scale(h.plugin,scale);
       #endif
        uint32_t wide=0,high=0; gui->get_size(h.plugin,&wide,&high);
       #if !JUCE_MAC
        check(std::abs((double)wide-plain*scale)<3,"it follows the screen's scaling of "+String(roundToInt(scale*100))+"%");
       #endif
        Component frame; frame.setOpaque(true); frame.setBounds(40,40,roundToInt(wide/scale),roundToInt(high/scale)); frame.addToDesktop(ComponentPeer::windowHasTitleBar); frame.setVisible(true);
       #if JUCE_LINUX
        w.x11=(clap_xwnd)(pointer_sized_uint)frame.getWindowHandle();
       #else
        w.ptr=frame.getWindowHandle();
       #endif
        check(gui->set_parent(h.plugin,&w) && gui->show(h.plugin),"and placed in the DAW's window"); h.idle(1000);
        check(wide>300 && high>200,"its size is "+String((int)wide)+" x "+String((int)high));
       #ifdef _WIN32
        if(argc>3) picture(w.ptr,File(String(CharPointer_UTF8(argv[3]))).getChildFile("clap.png"));
       #endif
        const float still=h.playNote(); if(known) check(still>.01f,"playing goes on with the window open");
        uint32_t sameW=0,sameH=0; gui->get_size(h.plugin,&sameW,&sameH); check(sameW==wide && sameH==high,"and its size has not drifted");
        gui->destroy(h.plugin); h.idle(200);
        check(gui->create(h.plugin,w.api,false) && gui->set_parent(h.plugin,&w),"it opens a second time"); h.idle(300); gui->destroy(h.plugin);
    }
    {
        const auto a=inside(saved), b=inside(again); int off=0;
        for(size_t i=0;i<jmin(a.size(),b.size());++i) if(std::abs(a[i]-b[i])>.002f){++off; printf("    setting %d: %.3f, %.3f\n",(int)i,a[i],b[i]);}
        check(!a.empty() && a.size()==b.size() && off==0,"all "+String((int)a.size())+" settings inside the plugin are the same after reopening, "+String(off)+" differ");
        if(known) check(a.size()>1 && std::abs(a[0]-.75f)<1e-3f && std::abs(a[1]-.37f)<1e-3f,"automating Macro 1 moved the linked control, and only that");
    }
    entry->deinit();
    CrashGuard::folder.deleteRecursively();
    }
    puts(failures?"FAILED":"PASSED"); return failures;
}
