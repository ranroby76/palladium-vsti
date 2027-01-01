// Drives the real rack with scripted plugins. Exits with the number of failed checks.
#include <juce_audio_utils/juce_audio_utils.h>
#include <deque>
#include <thread>
using namespace juce;

struct Script
{
    bool inst=true; int latency=0, prepareMs=0;
    bool wantsMessageThread=false, nan=false, impulse=false, tone=false, crash=false, die=false;
    int outs=1; bool side=false;            // extra stereo outputs, side chain input
};
static std::map<String,Script> world;       // plugin file -> behaviour
static bool extraParameter=false, shell=false, reportInner=false;
static std::atomic<int> resets{0}, notes{0}, ccs{0}, blocks{0};
static std::atomic<bool> sideNoise{false};
static std::vector<float> values;           // every value written to the first parameter
static std::vector<int64> positions;

struct MockPlugin final : AudioPluginInstance
{
    struct P final : HostedParameter
    {
        String id; std::atomic<float> v{.8f};
        P(String i):id(i){}
        String getParameterID() const override {return id;}
        float getValue() const override {return v;}
        void setValue(float x) override {v=x; if(id=="cutoff") values.push_back(x);}
        float getDefaultValue() const override {return .8f;}
        String getName(int) const override {return id;}
        String getLabel() const override {return {};}
        float getValueForText(const String&) const override {return 0;}
    };
    Script o; String file,title; int uid; std::deque<float> line[2];
    static BusesProperties buses(const Script& s)
    {
        BusesProperties b;
        if(!s.inst) b=b.withInput("i",AudioChannelSet::stereo());
        if(s.side) b=b.withInput("side",AudioChannelSet::stereo());
        for(int i=0;i<s.outs;++i) b=b.withOutput("o"+String(i),AudioChannelSet::stereo());
        return b;
    }
    MockPlugin(String f,Script s,String n,int u)
        : AudioPluginInstance(buses(s)),
          o(s),file(f),title(n),uid(u)
    {
        StringArray ids{"cutoff","reso"};
        if(extraParameter) ids.insert(0,"new");
        for(auto& id:ids) addHostedParameter(std::make_unique<P>(id));
        setLatencySamples(o.latency);
    }
    void fillInPluginDescription(PluginDescription& d) const override
    {d.name=title;d.fileOrIdentifier=reportInner?file+"/Contents/x86_64-linux/Inner.so":file;d.uniqueId=uid;d.isInstrument=o.inst;d.manufacturerName="T";d.pluginFormatName="T";}
    void prepareToPlay(double,int) override
    {
        if(o.wantsMessageThread){MessageManagerLock lock;}      // as JUCE's VST3 host does
        if(o.prepareMs) Thread::sleep(o.prepareMs);
    }
    void releaseResources() override {}
    void reset() override {++resets;}
    void processBlock(AudioBuffer<float>& b,MidiBuffer& m) override
    {
        ++blocks;
        if(o.die) std::_Exit(7);                // takes the process along, as a stack overflow would
        if(o.crash)
        {
            grip.enter();                       // a real crash leaves the plugin's own locks held
            *(volatile int*)nullptr=1;
        }
        for(int c=0;c<2*o.outs;++c)             // writes to every output it has, enabled or not
            if(c>=2) FloatVectorOperations::fill(b.getWritePointer(c),9.f,b.getNumSamples());
        if(o.side && b.getMagnitude(2,0,b.getNumSamples())!=0) sideNoise=true;
        for(auto e:m)
        {
            auto x=e.getMessage();
            if(x.isNoteOn()) ++notes;
            if(x.isNoteOff()) --notes;
            if(x.isController() && x.getControllerNumber()==21) ++ccs;
            if(o.impulse && x.isNoteOn() && e.samplePosition+o.latency<b.getNumSamples())
                for(int c=0;c<2;++c) b.setSample(c,e.samplePosition+o.latency,1.f);
        }
        if(o.tone) for(int c=0;c<2;++c) FloatVectorOperations::fill(b.getWritePointer(c),1.f,b.getNumSamples());
        if(!o.inst) b.applyGain(.5f);
        if(!o.inst && o.latency) for(int c=0;c<2;++c) for(int t=0;t<b.getNumSamples();++t)
        {
            auto& q=line[c]; q.push_back(b.getSample(c,t)); b.setSample(c,t,(int)q.size()>o.latency?q.front():0.f);
            if((int)q.size()>o.latency) q.pop_front();
        }
        if(o.nan) b.setSample(0,0,std::numeric_limits<float>::quiet_NaN());
        if(auto* h=getPlayHead()) if(auto p=h->getPosition()) positions.push_back(p->getTimeInSamples().orFallback(-1));
    }
    ~MockPlugin() override {const ScopedLock l(grip);}
    CriticalSection grip;
    const String getName() const override {return title;}
    bool acceptsMidi() const override {return true;}
    bool producesMidi() const override {return false;}
    double getTailLengthSeconds() const override {return 0;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override {return {};}
    void changeProgramName(int,const String&) override {}
    bool hasEditor() const override {return false;}
    AudioProcessorEditor* createEditor() override {return nullptr;}
    void getStateInformation(MemoryBlock& d) override
    {MemoryOutputStream s(d,false); for(auto* p:getParameters()){s.writeString(static_cast<P*>(p)->id);s.writeFloat(p->getValue());}}
    void setStateInformation(const void* d,int n) override
    {
        MemoryInputStream s(d,(size_t)n,false);
        while(!s.isExhausted()){auto id=s.readString();float v=s.readFloat();for(auto* p:getParameters())if(static_cast<P*>(p)->id==id)static_cast<P*>(p)->v=v;}
    }
};
struct MockFormat final : AudioPluginFormat
{
    String getName() const override {return "T";}
    void findAllTypesForFile(OwnedArray<PluginDescription>& r,const String& f) override
    {
        if(!world.count(f)) return;
        for(int i=0;i<(shell?3:1);++i) r.add(new PluginDescription(describe(f,i)));
    }
    static PluginDescription describe(const String& f,int i)
    {
        PluginDescription d;
        d.pluginFormatName="T";d.name=shell?"Shell "+String(i):f;d.fileOrIdentifier=f;d.uniqueId=i+1;d.isInstrument=world[f].inst;
        return d;
    }
    bool fileMightContainThisPluginType(const String&) override {return true;}
    String getNameOfPluginFromIdentifier(const String& s) override {return s;}
    bool pluginNeedsRescanning(const PluginDescription&) override {return false;}
    bool doesPluginStillExist(const PluginDescription&) override {return true;}
    bool canScanForPlugins() const override {return false;}
    bool isTrivialToScan() const override {return true;}
    StringArray searchPathsForPlugins(const FileSearchPath&,bool,bool) override
    {StringArray s; for(auto& w:world) s.add(w.first); return s;}
    FileSearchPath getDefaultLocationsToSearch() override {return {};}
    bool requiresUnblockedMessageThreadDuringCreation(const PluginDescription&) const override {return false;}
    void createPluginInstance(const PluginDescription& d,double,int,PluginCreationCallback cb) override
    {cb(std::make_unique<MockPlugin>(d.fileOrIdentifier,world[d.fileOrIdentifier],d.name,d.uniqueId),{});}
};
#define VST3PluginFormat MockFormat
#include "../src/Palladium.cpp"
#undef VST3PluginFormat

static int failures=0;
static void check(bool ok,const String& what)
{
    if(!ok) ++failures;
    printf("  %s  %s\n",ok?"ok  ":"FAIL",what.toRawUTF8());
}
static void section(const char* name){printf("%s\n",name);}
struct Counter final : AudioProcessorListener
{
    int n=0;
    void audioProcessorParameterChanged(AudioProcessor*,int,float) override {}
    void audioProcessorChanged(AudioProcessor*,const ChangeDetails& d) override {n+=d.nonParameterStateChanged;}
};
struct Song final : AudioPlayHead
{
    Optional<PositionInfo> getPosition() const override
    {PositionInfo p;p.setTimeInSamples((int64)1000);p.setIsPlaying(true);return p;}
};
static float param(Rack& r,int slot,int a=0){return r.slots[slot].plugin->getParameters()[a]->getValue();}
static AudioBuffer<float> run(Rack& r,int n=512,MidiBuffer m={},bool bypassed=false)
{
    AudioBuffer<float> b(2,n);
    const ScopedLock lock(r.getCallbackLock());
    if(bypassed) r.processBlockBypassed(b,m); else r.processBlock(b,m);
    return b;
}
static MidiBuffer midi(const MidiMessage& m,int at=0){MidiBuffer b;b.addEvent(m,at);return b;}
static MemoryBlock save(Rack& r){MemoryBlock d;r.getStateInformation(d);return d;}
static void open(Rack& r,const MemoryBlock& d){r.setStateInformation(d.getData(),(int)d.getSize());}
static void link(Rack& r,int slot,Rack::Link l){auto v=r.linksOf(slot);v.push_back(l);r.setLinks(slot,v);}
void pumpEvents(int ms);
static void pump(int ms){pumpEvents(ms);}

static void projects()
{
    section("Projects");
    Rack r; r.prepareToPlay(48000,512); r.load(0,"synth"); r.load(1,"fx");
    { Panel p(r); p.assign(0,2,r.slots[0].plugin,0); }
    run(r);
    check(param(r,0)==.8f,"linking does not move the parameter");
    link(r,0,{0,1,.5f,.75f,.25f,.5f});
    r.level[2]->setValueNotifyingHost(.4f); r.mute[1]->setValueNotifyingHost(1); r.bypass[1]->setValueNotifyingHost(1);
    r.cc[4]=128+21;
    r.controls[3]->setValueNotifyingHost(.3f);
    const float lvl=r.level[2]->get();
    auto d=save(r);
    Rack q; q.prepareToPlay(48000,512); open(q,d); for(int i=0;i<10;++i) run(q);
    check(param(q,0)==.8f,"reopening keeps the sound (cutoff "+String(param(q,0))+")");
    q.controls[2]->setValueNotifyingHost(.5f); for(int i=0;i<10;++i) run(q);
    check(std::abs(param(q,0)-.5f)<1e-5f,"the macro still drives its parameter");
    check(std::abs(q.level[2]->get()-lvl)<1e-4f && q.mute[1]->get() && q.bypass[1]->get() && std::abs(q.controls[3]->get()-.3f)<1e-6f,"slot controls are restored: "+String(q.level[2]->get(),6)+"="+String(lvl,6)+" mute "+String((int)q.mute[1]->get())+" bypass "+String((int)q.bypass[1]->get())+" macro "+String(q.controls[3]->get(),6));
    check(q.cc[4]==128+21,"learned MIDI CC is restored");
    check(q.getNumPrograms()==1 && q.getProgramName(0).isNotEmpty(),"the host sees one named preset");
    { const auto was=save(q); q.setCurrentProgram(0); run(q); check(save(q)==was && q.slots[0].plugin,"selecting the preset changes nothing"); }
    auto l=q.linksOf(0);
    check(l.size()==2 && l[1].lo==.75f && l[1].hi==.25f && l[1].curve==.5f && l[1].knob==0,"range, inversion and curve are restored");

    extraParameter=true; { Rack z; open(z,d); auto k=z.linksOf(0);
        check(k.size()==2 && z.slots[0].plugin->getParameters()[k[0].param]->getName(20)=="cutoff","links follow parameters by ID when a plugin update moves them"); }
    extraParameter=false;

    auto xml=AudioProcessor::getXmlFromBinary(d.getData(),(int)d.getSize());
    xml->removeAttribute("version");
    for(auto* e:xml->getChildWithTagNameIterator("slot"))
    {
        while(auto* c=e->getChildByName("PLUGIN")) e->removeChildElement(c,true);
        for(auto* m:e->getChildWithTagNameIterator("link")) for(auto* a:{"id","lo","hi","curve"}) m->removeAttribute(a);
    }
    MemoryBlock old; AudioProcessor::copyXmlToBinary(*xml,old);
    { Rack z; open(z,old); auto k=z.linksOf(0); check(z.slots[0].plugin && k.size()==2 && k[0].param==0 && k[1].hi==1,"projects from 0.1.0 still open"); }
}
static void missing()
{
    section("Missing plugins");
    Rack r; r.load(0,"synth"); r.load(4,"imp"); link(r,0,{2,0,0});
    static_cast<MockPlugin::P*>(r.slots[0].plugin->getParameters()[0])->v=.33f;
    auto d=save(r), kept=d;
    auto synth=world["synth"]; world.erase("synth");
    {
        Rack q; open(q,d);
        check(!q.slots[0].plugin && q.slots[0].lost && q.slots[4].plugin,"the slot is kept and the others load");
        check(q.status.contains("synth"),"the user is told: "+q.status);
        kept=save(q);
        world["moved"]=synth;
        check(q.load(0,"moved",q.slots[0].lost.get()) && std::abs(param(q,0)-.33f)<1e-6f && q.linksOf(0).size()==1,"locating the plugin brings back settings and links");
        world.erase("moved");
    }
    world["synth"]=synth;
    { Rack z; open(z,kept); check(z.slots[0].plugin && std::abs(param(z,0)-.33f)<1e-6f && z.linksOf(0).size()==1,"saving while it is missing loses nothing"); }
    auto away=AudioProcessor::getXmlFromBinary(kept.getData(),(int)kept.getSize())->toString();
   #if JUCE_WINDOWS
    const String moved="C:\\new\\synth.vst3";
   #else
    const String moved="/new/synth.vst3";       // the project comes from Windows
   #endif
    world.erase("synth"); world[moved]=synth;
    away=away.replace("path=\"synth\"","path=\"C:\\old\\synth.vst3\"");
    auto x=parseXML(away); MemoryBlock m; AudioProcessor::copyXmlToBinary(*x,m);
    { Rack z; open(z,m); check(z.slots[0].plugin!=nullptr,"a plugin in another folder is found by file name"); }
    // JUCE names the inner library on Linux, and cannot open that.
    world["/p/Inner.vst3"]=synth; reportInner=true;
    { Rack z; z.load(0,"/p/Inner.vst3"); const auto d=save(z); Rack y; open(y,d); check(y.slots[0].plugin!=nullptr,"a project names the plugin's folder, not the library inside it"); }
    reportInner=false; world.erase("/p/Inner.vst3");
    world.erase(moved); world["synth"]=synth;
}
static void latency()
{
    section("Latency");
    Rack r; r.load(0,"lat"); r.load(4,"imp"); r.controls[1]->setValueNotifyingHost(0); r.prepareToPlay(48000,1024);
    auto where=[&]{auto b=run(r,1024,midi(MidiMessage::noteOn(1,60,1.f),10));StringArray s;for(int i=0;i<1024;++i)if(b.getSample(0,i)!=0)s.add(String(i));return s.joinIntoString(",");};
    auto w=where(); check(w=="522","both slots land together at 522: "+w);
    check(r.getLatencySamples()==512,"512 samples are reported to the host");
    r.load(5,"fxlat"); run(r,1024); run(r,1024); w=where(); check(w=="522" && r.getLatencySamples()==512,"a delayed effect in the faster slot stays aligned: "+w);
    r.bypass[5]->setValueNotifyingHost(1); run(r,1024); run(r,1024); w=where(); check(w=="522" && r.getLatencySamples()==512,"bypassing it stays aligned: "+w);
    r.replace(0,{}); check(r.getLatencySamples()==100,"removing the slow plugin updates the report");
}
static void audio()
{
    section("Audio");
    {
        Rack r; r.prepareToPlay(48000,512); r.load(0,"synth"); int z=resets;
        r.setNonRealtime(true); check(r.slots[0].plugin->isNonRealtime(),"offline rendering reaches hosted plugins");
        r.reset(); check(resets>z,"host resets reach hosted plugins"); r.setNonRealtime(false);
        notes=0; run(r,512,midi(MidiMessage::noteOn(1,60,1.f))); r.reset(); run(r); check(notes==0,"a reset releases held notes");
        run(r,512,midi(MidiMessage::noteOn(1,60,1.f))); run(r,512,midi(MidiMessage::noteOff(1,60)),true); check(notes<=0,"notes released during bypass do not hang");
        notes=0; run(r,512,midi(MidiMessage::noteOn(1,60,1.f)),true); check(notes==0,"no new notes start during bypass");
    }
    {
        Rack r; r.load(0,"nan"); r.load(4,"tone"); r.controls[0]->setValueNotifyingHost(1); r.controls[1]->setValueNotifyingHost(0); r.prepareToPlay(48000,512);
        auto b=run(r); check(b.getSample(0,0)==1.f && b.getSample(1,511)==1.f,"invalid audio from one slot leaves the others intact"); r.timerCallback(); check(r.status.contains("invalid audio"),"and it is reported");
        b=run(r,512,{},true); run(r,512,{},true); b=run(r,512,{},true); check(b.getMagnitude(0,512)==0.f,"bypass is silent");
    }
    {
        Rack r; r.load(0,"tone"); r.load(4,"tone"); r.controls[0]->setValueNotifyingHost(0); r.controls[1]->setValueNotifyingHost(0); r.prepareToPlay(48000,512);
        auto last=[&]{for(int i=0;i<4;++i)run(r);return run(r).getSample(0,511);};
        check(last()==1.f,"unity at 0 dB");
        r.level[0]->setValueNotifyingHost(r.level[0]->convertTo0to1(-6)); check(std::abs(last()-.5012f)<.001f,"level fader");
        r.mute[0]->setValueNotifyingHost(1); check(last()==0,"mute"); r.mute[0]->setValueNotifyingHost(0);
        r.solo[1]->setValueNotifyingHost(1); check(last()==0,"solo of another slot"); r.solo[0]->setValueNotifyingHost(1); check(std::abs(last()-.5012f)<.001f,"solo"); 
        r.level[0]->setValueNotifyingHost(r.level[0]->convertTo0to1(0)); r.load(1,"fx"); check(std::abs(last()-.5f)<1e-5f,"effect is heard");
        r.bypass[1]->setValueNotifyingHost(1); auto b=run(r); float jump=0; for(int i=1;i<512;++i)jump=jmax(jump,std::abs(b.getSample(0,i)-b.getSample(0,i-1)));
        check(jump<.01f && std::abs(last()-1.f)<1e-5f,"effect bypass is smooth");
    }
    {
        Rack r; r.load(0,"synth"); r.prepareToPlay(48000,128); Song song; r.setPlayHead(&song); positions.clear(); run(r,512); r.setPlayHead(nullptr);
        check(positions==std::vector<int64>{1000,1128,1256,1384},"song position advances inside a long block");
    }
}
static void control()
{
    section("Links and MIDI");
    Rack r; r.load(0,"synth"); r.prepareToPlay(48000,512); link(r,0,{2,0,0});
    values.clear(); r.controls[2]->setValueNotifyingHost(1); run(r); run(r);
    float step=0; for(size_t i=1;i<values.size();++i) step=jmax(step,std::abs(values[i]-values[i-1]));
    check(values.size()>5 && step<.12f && values.back()==1.f,"macro moves are smoothed ("+String(values.size())+" steps, largest "+String(step,3)+")");
    r.setLinks(0,{{2,0,-1,.75f,.25f}}); run(r); check(param(r,0)==.25f,"inverted range at full");
    r.controls[2]->setValueNotifyingHost(0); run(r); run(r); check(param(r,0)==.75f,"inverted range at zero");
    r.setLinks(0,{{2,0,-1,0,1,1.f}}); r.controls[2]->setValueNotifyingHost(.5f); run(r); run(r); check(std::abs(param(r,0)-std::pow(.5f,.125f))<1e-4f,"curve");
    r.setLinks(0,{{0,0,.5f}}); r.controls[0]->setValueNotifyingHost(.9f); run(r); run(r); check(std::abs(param(r,0)-.9f)<1e-5f,"the pad drives a parameter");
    r.learning=3; ccs=0; run(r,512,midi(MidiMessage::controllerEvent(2,21,127))); 
    check(r.cc[3]==2*128+21 && r.controls[3]->get()==1.f && r.learning==-1,"MIDI learn"); r.timerCallback(); check(r.status.contains("CC 21 on channel 2"),"MIDI learn is confirmed");
    run(r,512,midi(MidiMessage::controllerEvent(2,21,0))); check(r.controls[3]->get()==0.f && ccs==0,"the CC moves the macro and is not passed on");
    run(r,512,midi(MidiMessage::controllerEvent(1,21,99))); check(r.controls[3]->get()==0.f && ccs==1,"other channels are untouched");
}
static void host()
{
    section("Host");
    Rack r; Counter c; r.addListener(&c); auto more=[&]{int n=c.n;c.n=0;return n>0;};
    r.load(0,"synth"); check(more(),"loading marks the project as changed");
    link(r,0,{2,0,0}); check(more(),"linking"); r.setLinks(0,{}); check(more(),"clearing links");
    r.slots[0].plugin->getParameters()[0]->beginChangeGesture(); r.slots[0].plugin->getParameters()[0]->endChangeGesture(); r.timerCallback(); check(more(),"editing inside a hosted plugin");
    auto d=save(r); more(); open(r,d); r.timerCallback(); check(!more(),"opening a project does not");
    r.replace(0,{}); check(more(),"removing"); r.removeListener(&c);
    shell=true; OwnedArray<PluginDescription> list; r.findTypes(0,"synth",list); check(list.size()==3,"all plugins in a shell are offered");
    r.load(0,"synth",nullptr,list[2]); check(r.slots[0].plugin->getName()=="Shell 2","the chosen one loads"); d=save(r); Rack q; open(q,d); check(q.slots[0].plugin->getName()=="Shell 2","and is restored"); shell=false;
    Panel p(r); AssignmentSign sign(p); r.load(0,"synth"); r.setLinks(0,{{2,0,0,.2f,.6f,.5f},{0,1,.5f}});
    auto f=File::createTempFile("pmap"); check(sign.writeLinks(f),"link file is written"); sign.clearLinks(); check(sign.readLinks(f) && r.linksOf(0).size()==2 && r.linksOf(0)[0].hi==.6f && r.linksOf(0)[1].knob==0,"and read back with ranges and pad links"); f.deleteFile();
}
static void threads()
{
    section("Threads");
    {
        Rack r; r.load(4,"tone"); r.prepareToPlay(48000,128); std::atomic<bool> stop{false}; double worst=0;
        std::thread t([&]{while(!stop){auto a=Time::getMillisecondCounterHiRes();run(r,128);worst=jmax(worst,Time::getMillisecondCounterHiRes()-a);Thread::sleep(1);}});
        Thread::sleep(50); r.load(0,"slow"); r.load(0,"slow"); Thread::sleep(50); stop=true; t.join();
        check(worst<100,"loading a plugin that takes 400 ms to prepare does not hold up the audio (worst block "+String(worst,1)+" ms)");
    }
    {
        Rack r; r.load(0,"needy"); r.load(4,"needy"); std::unique_ptr<AudioProcessorEditor> e(r.createEditor());
        std::atomic<int> done{0}; std::atomic<bool> stop{false};
        std::thread h([&]{for(int i=0;i<150 && !stop;++i){r.prepareToPlay(48000,i%2?256:512);if(i%10==0)r.releaseResources();++done;}});
        std::thread a([&]{while(!stop)run(r,300);});
        auto until=Time::getMillisecondCounter()+15000; int loads=0; while(done<150 && Time::getMillisecondCounter()<until){pump(20);r.load(1,"fx");r.replace(1,{});++loads;}
        const int got=done; stop=true; for(int i=0;i<100 && got<150;++i)pump(20); 
        if(got<150){check(false,"host thread prepares while the editor runs: stuck after "+String(got));std::fflush(stdout);std::_Exit(99);}
        h.join(); a.join(); check(true,"150 prepares from a host thread, with the editor open, audio running and "+String(loads)+" plugin swaps");
        r.prepareToPlay(48000,256); check(r.slots[0].ready.block==256 && r.slots[4].ready.block==256,"every plugin ends up prepared for the last setup");
    }
    {
        Rack r; r.load(0,"needy"); auto d=save(r); Rack q; std::atomic<int> step{0}; MemoryBlock back;
        std::thread h([&]{q.setStateInformation(d.getData(),(int)d.getSize());step=1;q.getStateInformation(back);step=2;});
        for(int i=0;i<100 && step<2;++i)pump(20); h.join(); check(q.slots[0].plugin && back.getSize()>0,"state can be set and read from a host thread");
        std::thread b([&]{q.setStateInformation(d.getData(),(int)d.getSize());q.getStateInformation(back);step=3;});
        auto t=Time::getMillisecondCounter(); while(step<3 && Time::getMillisecondCounter()-t<12000)Thread::sleep(10);     // a host that blocks its own message thread
        check(step==3 && back==d,"a host that blocks the message thread recovers and gets the full state"); b.join(); pump(100); check(q.slots[0].plugin!=nullptr,"and the plugins arrive afterwards");
    }
}
static void buses()
{
    section("Plugins with several buses");
    Rack r; r.load(0,"multi"); r.load(1,"side"); r.controls[0]->setValueNotifyingHost(0); r.controls[1]->setValueNotifyingHost(0); r.prepareToPlay(48000,512);
    check(r.slots[0].plugin && r.slots[0].plugin->getTotalNumOutputChannels()==8,"extra outputs stay on");
    check(r.slots[1].plugin && r.slots[1].plugin->getTotalNumInputChannels()==4,"a side chain stays on");
    link(r,0,{0,0}); sideNoise=false;
    for(int n:{512,100,512,1300}) {r.controls[0]->setValueNotifyingHost(n==100?.01f:0.f); run(r,n);}
    for(int i=0;i<8;++i) run(r);
    auto b=run(r); check(b.getSample(0,0)==.5f && b.getSample(1,511)==.5f,"only the main output is heard "+String(b.getSample(0,0)));
    check(!sideNoise,"the side chain is fed silence");
    r.prepareToPlay(44100,2048); b=run(r,2048); check(b.getSample(0,2047)==.5f,"still right after a new block size");
}
// A crash leaves locks held by the audio thread, so these blocks need a thread of their own.
static AudioBuffer<float> runApart(Rack& r){AudioBuffer<float> b; std::thread([&]{b=run(r);}).join(); return b;}
[[maybe_unused]] static void caught()
{
    section("Plugins that crash while playing");
    Rack r; r.prepareToPlay(48000,512); r.controls[0]->setValueNotifyingHost(1); r.controls[1]->setValueNotifyingHost(0); for(int i=0;i<4;++i) run(r);
    world["faulty"].crash=false; r.load(0,"faulty"); r.load(4,"tone"); link(r,0,{3,0,-1,.1f,.6f}); r.slots[0].plugin->getParameters()[1]->setValue(.33f);
    save(r); world["faulty"].crash=true; static_cast<MockPlugin*>(r.slots[0].plugin.get())->o.crash=true;
    auto b=runApart(r); check(b.getSample(0,511)==1.f,"the crash is caught and the other slots play on");
    WaitableEvent got; std::thread t([&]{const ScopedLock l(r.getCallbackLock());got.signal();}); check(got.wait(2000),"the audio lock is free again, so the host cannot freeze"); t.join();
    const int count=blocks; run(r); check(blocks==count+1,"the crashed plugin is not called again");
    r.prepareToPlay(44100,256); run(r);
    check(!r.slots[0].plugin && r.slots[0].lost && r.status.contains("crashed"),"its slot is switched off: "+r.status);
    world["faulty"].crash=false; auto d=save(r); Rack q; open(q,d);
    check(q.slots[0].plugin && param(q,0,1)==.33f && q.linksOf(0).size()==1 && q.linksOf(0)[0].hi==.6f,"its settings and links are kept");
    static_cast<MockPlugin*>(q.slots[0].plugin.get())->o.crash=true; q.prepareToPlay(48000,512); runApart(q); q.timerCallback();
    check(q.load(0,"faulty",q.slots[0].lost.get()) && param(q,0,1)==.33f,"it can be loaded again");
    static_cast<MockPlugin*>(q.slots[0].plugin.get())->o.crash=true; runApart(q); // destroyed right after a crash
}
static void windowSize()
{
    section("Window size");
    check(WindowSize::load()==100,"100% is the default");
    WindowSize::file().replaceWithText("junk"); check(WindowSize::load()==100,"a damaged file is ignored");
    WindowSize::save(3); check(WindowSize::load()==50,"never below 50%"); WindowSize::file().deleteFile();
}
static void crashes()
{
    section("Crashing plugins");
    auto exe=File::getSpecialLocation(File::currentExecutableFile).getFullPathName();
    Rack r; r.load(0,"bomb"); r.load(4,"tone"); auto d=save(r);
    auto crash=[&](const char* how){ChildProcess c;c.start(StringArray{exe,how,CrashGuard::folder.getFullPathName()});c.waitForProcessToFinish(20000);return c.getExitCode();};
    const auto code=crash("crash"); check(code!=0,"a plugin kills the process on its first block");
    Rack q; q.prepareToPlay(48000,512); open(q,d);
    check(!q.slots[0].plugin && q.slots[0].lost && q.slots[4].plugin,"next time only that plugin is skipped: "+q.status);
    check(save(q).getSize()>0 && Rack::lostName(*q.slots[0].lost)=="bomb","its settings are kept");
    world["bomb"].die=false; check(q.load(0,"bomb",q.slots[0].lost.get()) && !CrashGuard::isBlocked("bomb"),"trying again loads it and clears the block");
    {
        CrashGuard mine; mine.beginLoading(3,"alive");
        check(!CrashGuard::isBlocked("alive") && !CrashGuard::folder.findChildFiles(File::findFiles,false,"*.guard").isEmpty(),"the page of a living rack is left alone");
        mine.endLoading();
    }
    { Rack a; a.load(0,"tone"); check(!CrashGuard::isBlocked("tone"),"a living rack is not mistaken for a crash"); }
    world["bomb"].die=true;
}
int main(int argc,char** argv)
{
    setvbuf(stdout,nullptr,_IONBF,0);
    ScopedJuceInitialiser_GUI init;
    Script none;
    auto make=[&](auto change){Script s;change(s);return s;};
    world={{"synth",none},{"fx",make([](auto& s){s.inst=false;})},{"fxlat",make([](auto& s){s.inst=false;s.latency=100;})},
        {"lat",make([](auto& s){s.latency=512;s.impulse=true;})},{"imp",make([](auto& s){s.impulse=true;})},
        {"slow",make([](auto& s){s.prepareMs=400;})},{"nan",make([](auto& s){s.nan=true;})},{"tone",make([](auto& s){s.tone=true;})},
        {"needy",make([](auto& s){s.wantsMessageThread=true;})},{"bomb",make([](auto& s){s.die=true;})},
        {"faulty",none},{"multi",make([](auto& s){s.tone=true;s.outs=4;})},{"side",make([](auto& s){s.inst=false;s.side=true;})}};
    if(argc>2)
    {
        CrashGuard::folder=File(argv[2]);
        std::set_terminate([]{std::_Exit(7);});
        Rack r; r.prepareToPlay(48000,512); r.load(4,"tone"); run(r); r.load(0,"bomb"); run(r);
        return 0;
    }
    CrashGuard::folder=File::getSpecialLocation(File::tempDirectory).getChildFile("palladium-test-"+Uuid().toString());
    projects(); missing(); latency(); audio(); control(); host(); threads(); buses();
   #ifdef _MSC_VER
    caught();       // elsewhere a crash ends the DAW, and the next start skips the plugin
   #endif
    windowSize(); crashes();
    check(CrashGuard::folder.findChildFiles(File::findFiles,false,"*.guard").isEmpty(),"no guard files are left behind");
    CrashGuard::folder.deleteRecursively();
    printf("%d failed\n",failures);
    return failures;
}
