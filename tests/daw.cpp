// Saves and reopens a project through the BUILT Palladium VST3, the way a DAW does.
// Arguments: <Palladium.vst3> <instrument.vst3> [effect.vst3]
#include "../src/Palladium.cpp"
#include <pluginterfaces/vst/ivstcomponent.h>
#include <pluginterfaces/vst/ivstunits.h>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static int failures=0;
static void check(bool ok,const String& what){printf("  %s  %s\n",ok?"ok  ":"FAIL",what.toRawUTF8());failures+=!ok;}
// JUCE's host keeps a VST3's own state in base 64 inside some XML.
static MemoryBlock wrap(const MemoryBlock& own)
{
    XmlElement xml("VST3PluginState"); xml.createNewChildElement("IComponent")->addTextElement(own.toBase64Encoding());
    MemoryBlock d; AudioProcessor::copyXmlToBinary(xml,d); return d;
}
static std::unique_ptr<XmlElement> unwrap(const MemoryBlock& d)
{
    MemoryBlock own;
    auto xml=AudioProcessor::getXmlFromBinary(d.getData(),(int)d.getSize());
    if(!xml || !xml->getChildByName("IComponent") || !own.fromBase64Encoding(xml->getChildByName("IComponent")->getAllSubText())) return {};
    return AudioProcessor::getXmlFromBinary(own.getData(),(int)own.getSize());
}
static std::unique_ptr<XmlElement> ownState(AudioPluginInstance& p){MemoryBlock d;p.getStateInformation(d);return unwrap(d);}
// JUCE's host ignores the name of a single preset, so ask the plugin directly.
static String presetName(AudioPluginInstance& p)
{
    Steinberg::Vst::IUnitInfo* units=nullptr; String name;
    if(p.getVST3Client()->getIComponentPtr()->queryInterface(Steinberg::Vst::IUnitInfo_iid,(void**)&units)!=Steinberg::kResultOk || !units) return {};
    Steinberg::Vst::ProgramListInfo list{}; Steinberg::Vst::String128 text{};
    if(units->getProgramListCount()==1 && units->getProgramListInfo(0,list)==Steinberg::kResultOk && list.programCount==1
        && units->getProgramName(list.id,0,text)==Steinberg::kResultOk) name=String(CharPointer_UTF16((const CharPointer_UTF16::CharType*)text));
    units->release(); return name;
}
static String slots(const XmlElement& x)
{
    String s;
    for(auto* e:x.getChildWithTagNameIterator("slot"))
    {
        auto* d=e->getChildByName("PLUGIN");
        s<<e->getStringAttribute("index")<<"="<<(d?d->getStringAttribute("name"):"?");
        for(auto* l:e->getChildWithTagNameIterator("link")) s<<" link "<<l->getStringAttribute("k")<<">"<<l->getStringAttribute("id")<<" "<<l->getStringAttribute("lo")<<".."<<l->getStringAttribute("hi");
        s<<"; ";
    }
    return s;
}
// Inside the rack a plugin may store the same settings in different bytes, so compare its parameters.
// Runs the message loop, which some plugins need to finish restoring.
static void wait(int ms)
{
    const auto start=Time::getMillisecondCounter();
    while(Time::getMillisecondCounter()-start<(uint32)ms)
    {
        MSG m; while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}
        Thread::sleep(5);
    }
}
static std::vector<float> settings(const XmlElement& x,int slot)
{
    MemoryBlock d; AudioProcessor::copyXmlToBinary(x,d);
    Rack r; r.setStateInformation(d.getData(),(int)d.getSize()); wait(1000); std::vector<float> v;
    if(auto p=r.slots[slot].plugin) for(auto* a:p->getParameters()) v.push_back(a->getValue());
    return v;
}
int main(int argc,char** argv)
{
    if(argc<3){puts("usage: palladium_daw <Palladium.vst3> <instrument.vst3> [effect.vst3]");return 99;}
    setvbuf(stdout,nullptr,_IONBF,0);
    {
    ScopedJuceInitialiser_GUI init;
    CrashGuard::folder=File::getSpecialLocation(File::tempDirectory).getChildFile("palladium-test-"+Uuid().toString());
    VST3PluginFormat format; OwnedArray<PluginDescription> found; format.findAllTypesForFile(found,String(CharPointer_UTF8(argv[1]))); String error;
    if(found.isEmpty()){puts("FAILED: no plugin in that file");return 1;}
    auto open=[&]{auto p=format.createInstanceFromDescription(*found[0],48000,512,error);p->setPlayConfigDetails(0,2,48000,512);p->prepareToPlay(48000,512);return p;};
    auto play=[](AudioPluginInstance& p,bool note){AudioBuffer<float> b(2,512);float peak=0;for(int i=0;i<60;++i){MidiBuffer m;if(note && i==2)m.addEvent(MidiMessage::noteOn(1,60,.9f),0);b.clear();p.processBlock(b,m);peak=jmax(peak,b.getMagnitude(0,512));}return peak;};

    // A project made by hand: an instrument with two changed controls and a link, an effect, pad, macro, level, CC.
    MemoryBlock project; int changed=-1;
    {
        Rack r; r.prepareToPlay(48000,512); r.load(0,String(CharPointer_UTF8(argv[2]))); if(argc>3) r.load(1,String(CharPointer_UTF8(argv[3])));
        auto p=r.slots[0].plugin; if(!p){puts(r.status.toRawUTF8());return 1;}
        int count=0; auto& all=p->getParameters();
        for(int i=0;i<all.size() && count<2;++i) if(all[i]->isAutomatable() && all[i]!=p->getBypassParameter() && !all[i]->getName(8).startsWith("MIDI CC"))
            {if(count==0) r.setLinks(0,{{2,i,0,.2f,.9f,.3f}}); else {changed=i; all[i]->setValue(.37f);} ++count;}
        AudioBuffer<float> b(2,512); MidiBuffer m; for(int i=0;i<8;++i) r.processBlock(b,m);
        r.controls[0]->setValueNotifyingHost(.25f); r.controls[3]->setValueNotifyingHost(.6f); r.level[0]->setValueNotifyingHost(.8f); r.cc[2]=128+74;
        r.getStateInformation(project);
    }
    const auto made=AudioProcessor::getXmlFromBinary(project.getData(),(int)project.getSize());
    std::unique_ptr<XmlElement> saved; MemoryBlock file;
    {
        auto daw=open();
            const auto preset=presetName(*daw);
        check(preset=="Default","the DAW sees one preset, '"+preset+"'");
        bool visible=false; for(auto* a:daw->getParameters()) visible=visible || a->getName(40)=="Program";
        check(!visible,"and no extra control for it");
        const auto d=wrap(project); daw->setStateInformation(d.getData(),(int)d.getSize()); play(*daw,false); wait(1500);
        daw->setCurrentProgram(0); play(*daw,false);
        daw->getStateInformation(file); saved=unwrap(file);
        check(saved && slots(*saved)==slots(*made),"the plugin and its links are saved: "+(saved?slots(*saved):String("nothing")));
    }
    std::unique_ptr<XmlElement> again;
    {
        auto daw=open(); check(ownState(*daw) && slots(*ownState(*daw)).isEmpty(),"a new Palladium starts empty");
        daw->setStateInformation(file.getData(),(int)file.getSize());
        // A DAW may save right after loading, when copying a channel for instance.
        auto early=ownState(*daw); const auto* was=saved->getChildByName("slot"); const auto* is=early?early->getChildByName("slot"):nullptr;
        check(was && is && was->getStringAttribute("state").isNotEmpty() && was->getStringAttribute("state")==is->getStringAttribute("state"),"saving right after reopening loses nothing");
        wait(1500);
        const float peak=play(*daw,true); again=ownState(*daw);
        check(again && slots(*again)==slots(*saved),"the reopened project has the same plugins and links");
        bool same=again!=nullptr;
        if(again) for(int i=0;i<saved->getNumAttributes();++i) if(const auto n=saved->getAttributeName(i);std::abs(saved->getDoubleAttribute(n)-again->getDoubleAttribute(n))>1e-5){same=false;printf("    %s %s %s\n",n.toRawUTF8(),saved->getStringAttribute(n).toRawUTF8(),again->getStringAttribute(n).toRawUTF8());}
        check(same,"pad, macros, levels and MIDI CC are the same");
        printf("    peak of a note after reopening %.3f\n",peak);
    }
    // After Palladium has closed: some plugins cannot be used by two hosts at once.
    if(again){auto a=settings(*made,0),b=settings(*again,0); int off=0; for(size_t i=0;i<jmin(a.size(),b.size());++i) if(std::abs(a[i]-b[i])>.002f){++off; printf("    setting %d: %.3f, %.3f\n",(int)i,a[i],b[i]);}
        check(a.size()==b.size() && !a.empty() && off==0,"all "+String((int)a.size())+" settings inside the plugin are the same, "+String(off)+" differ");
        if(changed>=0) printf("    the changed one: %.3f, %.3f after reopening\n",a[(size_t)changed],b[(size_t)changed]);}
    CrashGuard::folder.deleteRecursively();
    }
    puts(failures?"FAILED":"PASSED"); return failures;
}
