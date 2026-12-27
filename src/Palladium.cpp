#include <juce_audio_utils/juce_audio_utils.h>
#include <cmath>
using namespace juce;

struct Rack final : AudioProcessor
{
    using Plugin = std::shared_ptr<AudioPluginInstance>;
    struct Link { int knob, param; float last = -1; };
    struct Slot { Plugin plugin; std::vector<Link> links; };
    Slot slots[16];
    AudioPluginFormatManager formats;
    AudioParameterFloat* controls[10];
    SmoothedValue<float> x, y;
    AudioBuffer<float> temp;
    MidiBuffer events;
    double rate = 44100;
    int block = 512;
    bool ready = false;
    String status;

    Rack() : AudioProcessor(BusesProperties().withOutput("Stereo", AudioChannelSet::stereo(), true))
    {
        formats.addFormat(std::make_unique<VST3PluginFormat>());
        for (int i=0; i<10; ++i)
        {
            String name = i==0 ? "X" : i==1 ? "Y" : "Macro " + String(i-1);
            addParameter(controls[i] = new AudioParameterFloat(ParameterID{"control"+String(i),1},
                name, 0.f, 1.f, i<2 ? .5f : 0.f));
        }
    }
    ~Rack() override { releaseResources(); }
    bool isBusesLayoutSupported(const BusesLayout& l) const override
    { return l.getMainOutputChannelSet()==AudioChannelSet::stereo(); }

    void prepareToPlay(double sr, int n) override
    {
        const ScopedLock lock(getCallbackLock());
        rate = sr; block = jmax(1,n);
        temp.setSize(2,block);
        events.ensureSize(16384);
        x.reset(sr,.015); y.reset(sr,.015);
        x.setCurrentAndTargetValue(controls[0]->get());
        y.setCurrentAndTargetValue(controls[1]->get());
        for(auto& s:slots) if(auto p=s.plugin)
        {
            if(ready) p->releaseResources();
            p->setRateAndBufferSizeDetails(rate,block);
            p->prepareToPlay(rate,block);
        }
        ready=true;
    }
    void releaseResources() override
    {
        const ScopedLock lock(getCallbackLock());
        if(ready) for(auto& s:slots) if(s.plugin) s.plugin->releaseResources();
        ready=false;
    }
    void replace(int i, Slot next)
    {
        Slot old;
        {
            const ScopedLock lock(getCallbackLock());
            if(ready && next.plugin)
            {
                next.plugin->setRateAndBufferSizeDetails(rate,block);
                next.plugin->prepareToPlay(rate,block);
            }
            old=std::move(slots[i]);
            slots[i]=std::move(next);
            if(ready && old.plugin) old.plugin->releaseResources();
        }
    }
    void load(int i, String path, XmlElement* saved=nullptr)
    {
        if(File(path).getFileNameWithoutExtension().equalsIgnoreCase("Palladium"))
        { status="Cannot host Palladium inside itself"; return; }
        OwnedArray<PluginDescription> list;
        formats.getFormat(0)->findAllTypesForFile(list,path);
        String error;
        for(auto* d:list)
        {
            if(d->isInstrument != (i%4==0) || d->name.equalsIgnoreCase("Palladium")) continue;
            double sr; int n;
            { const ScopedLock lock(getCallbackLock()); sr=rate; n=block; }
            Plugin p=formats.createPluginInstance(*d,sr,n,error);
            if(!p) continue;
            auto layout=p->getBusesLayout();
            for(int b=0;b<layout.inputBuses.size();++b)
                layout.inputBuses.set(b,b==0 && i%4 ? AudioChannelSet::stereo() : AudioChannelSet::disabled());
            for(int b=0;b<layout.outputBuses.size();++b)
                layout.outputBuses.set(b,b==0 ? AudioChannelSet::stereo() : AudioChannelSet::disabled());
            if(!p->setBusesLayout(layout) || p->getTotalNumOutputChannels()!=2
                || p->getTotalNumInputChannels()!=(i%4 ? 2 : 0))
            { error="Unsupported stereo layout"; continue; }
            Slot next{p,{}};
            if(saved)
            {
                MemoryBlock data;
                if(data.fromBase64Encoding(saved->getStringAttribute("state")) && data.getSize())
                    p->setStateInformation(data.getData(),(int)data.getSize());
                for(auto* m:saved->getChildIterator())
                {
                    int k=m->getIntAttribute("k"), a=m->getIntAttribute("a");
                    if(isPositiveAndBelow(k-2,8) && isPositiveAndBelow(a,p->getParameters().size()))
                        next.links.push_back({k,a});
                }
            }
            replace(i,std::move(next));
            status=p->getName()+" loaded";
            return;
        }
        status=error.isNotEmpty()?error:"Choose a compatible VST3 "+String(i%4?"effect":"instrument");
    }
    void processBlock(AudioBuffer<float>& out, MidiBuffer& midi) override
    {
        ScopedNoDenormals guard;
        out.clear();
        if(!ready || out.getNumChannels()<2){ midi.clear(); return; }
        x.setTargetValue(controls[0]->get());
        y.setTargetValue(controls[1]->get());
        for(int start=0;start<out.getNumSamples();start+=block)
        {
            int n=jmin(block,out.getNumSamples()-start);
            auto initialX=x, initialY=y;
            for(int ear=0;ear<4;++ear)
            {
                x=initialX; y=initialY;
                if(!slots[4*ear].plugin){ x.skip(n); y.skip(n); continue; }
                AudioBuffer<float> audio(temp.getArrayOfWritePointers(),2,n);
                audio.clear();
                for(int j=0;j<4;++j)
                {
                    auto& s=slots[4*ear+j];
                    if(auto* p=s.plugin.get())
                    {
                        for(auto& l:s.links)
                        {
                            float v=controls[l.knob]->get();
                            if(v!=l.last)
                            {
                                if(auto* a=p->getParameters()[l.param]) a->setValue(v);
                                l.last=v;
                            }
                        }
                        events.clear();
                        if(j==0 || p->acceptsMidi()) events.addEvents(midi,start,n,-start);
                        p->setPlayHead(getPlayHead());
                        p->processBlock(audio,events);
                    }
                }
                for(int t=0;t<n;++t)
                {
                    float u=x.getNextValue(), v=y.getNextValue();
                    float gain=std::sqrt((ear&1?u:1-u)*(ear&2?v:1-v));
                    for(int c=0;c<2;++c) out.addSample(c,start+t,gain*audio.getSample(c,t));
                }
            }
        }
        midi.clear();
    }
    void getStateInformation(MemoryBlock& dest) override
    {
        XmlElement root("Palladium");
        Slot copy[16];
        { const ScopedLock lock(getCallbackLock()); std::copy_n(slots,16,copy); }
        for(int i=0;i<10;++i) root.setAttribute("v"+String(i),controls[i]->get());
        for(int i=0;i<16;++i) if(auto p=copy[i].plugin)
        {
            auto* e=root.createNewChildElement("slot");
            e->setAttribute("index",i);
            e->setAttribute("path",p->getPluginDescription().fileOrIdentifier);
            MemoryBlock data;
            p->getStateInformation(data);
            e->setAttribute("state",data.toBase64Encoding());
            for(auto l:copy[i].links)
            {
                auto* m=e->createNewChildElement("link");
                m->setAttribute("k",l.knob); m->setAttribute("a",l.param);
            }
        }
        copyXmlToBinary(root,dest);
    }
    void setStateInformation(const void* data,int size) override
    {
        auto root=getXmlFromBinary(data,size);
        if(!root || !root->hasTagName("Palladium")) return;
        for(int i=0;i<10;++i) controls[i]->setValueNotifyingHost(
            jlimit(0.f,1.f,(float)root->getDoubleAttribute("v"+String(i))));
        for(int i=0;i<16;++i) replace(i,{});
        for(auto* e:root->getChildIterator())
        {
            int i=e->getIntAttribute("index",-1);
            if(isPositiveAndBelow(i,16)) load(i,e->getStringAttribute("path"),e);
        }
    }
    const String getName() const override {return "Palladium";}
    bool acceptsMidi() const override {return true;}
    bool producesMidi() const override {return false;}
    double getTailLengthSeconds() const override {return 10;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override {return {};}
    void changeProgramName(int,const String&) override {}
    bool hasEditor() const override {return true;}
    AudioProcessorEditor* createEditor() override;
};

#include "Panel.h"
