#pragma once
#include "CrashGuard.h"
void palladiumDelete(AudioPluginInstance*);

// Threads:
//   Only the message thread changes `slots` (under the callback lock), so it may read them freely.
//   The audio thread owns the callback lock while rendering.
//   Hosted plugins are created, prepared and saved on the message thread with NO lock held:
//   those calls can be slow, and JUCE's VST3 host waits for the message thread inside them.
struct Rack final : AudioProcessor, private AudioProcessorListener, private Timer
{
    using Plugin = std::shared_ptr<AudioPluginInstance>;
    using ChangeDetails = AudioProcessorListener::ChangeDetails;
    struct Link
    {
        int knob, param;
        float last = -1;            // control value the parameter last followed, -1 to force an update
        float lo = 0, hi = 1, curve = 0;
        float map(float v) const
        {
            if(curve!=0) v=std::pow(v,std::exp2(-3.f*curve));
            return jlimit(0.f,1.f,lo+(hi-lo)*v);
        }
    };
    struct Setup
    {
        double rate = 0; int block = 0; bool offline = false;
        bool operator==(const Setup&) const = default;
    };
    struct Slot
    {
        Plugin plugin;
        std::vector<Link> links;
        std::shared_ptr<XmlElement> lost;   // saved data of a plugin that could not be loaded
        String why;
        Setup ready;                        // the setup this plugin was last prepared for
        int latency = 0;
        AudioBuffer<float> wide;            // for plugins with more than one stereo bus
        std::shared_ptr<XmlElement> saved;  // as last loaded or saved, in case the plugin crashes
        bool dead = false;                  // crashed while playing, never to be called again
        int settling = 0;                   // timer ticks until a restored plugin counts as ready to be saved
    };
    static constexpr int numControls = 10;
    static constexpr int stepSize = 64;     // sub-block length while a linked control moves

    Slot slots[16];
    AudioPluginFormatManager formats;
    AudioParameterFloat* controls[numControls];
    AudioParameterFloat* level[4];
    AudioParameterBool* mute[4];
    AudioParameterBool* solo[4];
    AudioParameterBool* bypass[16]{};       // effects only
    String status;                          // message thread only

    // MIDI CC control. A source is channel*128 + controller, or -1.
    std::atomic<int> cc[numControls];
    std::atomic<int> learning{-1};

    Rack() : AudioProcessor(BusesProperties().withOutput("Stereo", AudioChannelSet::stereo(), true))
    {
        formats.addFormat(std::make_unique<VST3PluginFormat>());
        for(int i=0;i<numControls;++i)
        {
            cc[i].store(-1);
            String name = i==0 ? "X" : i==1 ? "Y" : "Macro " + String(i-1);
            addParameter(controls[i] = new AudioParameterFloat(ParameterID{"control"+String(i),1},
                name, 0.f, 1.f, i<2 ? .5f : 0.f));
        }
        // New parameters go after the original ten so existing automation keeps its place.
        for(int e=0;e<4;++e)
            addParameter(level[e] = new AudioParameterFloat(ParameterID{"level"+String(e),1},
                "Slot "+letter(e)+" Level", NormalisableRange<float>(-60.f,6.f,.1f), 0.f,
                AudioParameterFloatAttributes().withLabel("dB")));
        for(int e=0;e<4;++e)
            addParameter(mute[e] = new AudioParameterBool(ParameterID{"mute"+String(e),1},"Slot "+letter(e)+" Mute",false));
        for(int e=0;e<4;++e)
            addParameter(solo[e] = new AudioParameterBool(ParameterID{"solo"+String(e),1},"Slot "+letter(e)+" Solo",false));
        for(int i=0;i<16;++i) if(i%4)
            addParameter(bypass[i] = new AudioParameterBool(ParameterID{"bypass"+String(i),1},slotName(i)+" Bypass",false));
        feed.ensureSize(16384);
        events.ensureSize(16384);
        startTimerHz(10);
    }
    ~Rack() override
    {
        stopTimer();
        { const ScopedLock lock(life->lock); life->alive=false; }
        releaseResources();
        for(auto& s:slots) if(s.plugin){if(s.dead) abandon(s.plugin); else detach(*s.plugin);}
    }
    static String letter(int ear){return String::charToString((juce_wchar)(65+ear));}
    static String slotName(int i){return "Slot "+letter(i/4)+(i%4?" FX "+String(i%4):String(" instrument"));}
    static String controlName(int c){return c==0?"X pad":c==1?"Y pad":"Macro "+String(c-1);}
    static String parameterKey(AudioProcessorParameter* param)
    {
        if(auto* hosted=dynamic_cast<HostedAudioProcessorParameter*>(param))
            return hosted->getParameterID();
        return param->getName(128);
    }

    bool isBusesLayoutSupported(const BusesLayout& l) const override
    { return l.getMainOutputChannelSet()==AudioChannelSet::stereo(); }

    //==============================================================================
    void prepareToPlay(double sr, int n) override
    {
        {
            const ScopedLock lock(getCallbackLock());
            config={sr,jmax(1,n),isNonRealtime()};
            for(auto* b:{&temp,&dry,&path}) b->setSize(2,config.block);
            for(auto& s:smooth) s.reset(sr,.015);
            for(auto& s:trim) s.reset(sr,.015);
            for(auto& s:wet) s.reset(sr,.015);
            master.reset(sr,.01);
            settle();
            for(auto& r:rings) r.audio.clear();
            active=true;
        }
        // If the host blocks the message thread while it waits for us, carry on after a while.
        // The plugins then join as soon as the message thread has prepared them.
        onMessageThread([this]{prepareHosted();},5000);
    }
    void releaseResources() override
    {
        std::vector<Plugin> old;
        old.reserve(16);
        {
            const ScopedLock lock(getCallbackLock());
            active=false;
            for(auto& s:slots) if(s.plugin && s.ready.rate>0){s.ready={};old.push_back(s.plugin);}
        }
        for(auto& p:old) p->releaseResources();
    }
    void reset() override
    {
        panic=true;
        {
            const ScopedLock lock(getCallbackLock());
            for(auto& r:rings) r.audio.clear();
            if(!active) return;
        }
        // Resetting a VST3 deactivates it for a moment, which is only allowed on this thread.
        if(MessageManager::getInstance()->isThisTheMessageThread())
            for(auto& s:slots) if(s.plugin && s.ready.rate>0) s.plugin->reset();
    }
    void setNonRealtime(bool offline) noexcept override
    {
        if(offline==isNonRealtime()) return;
        AudioProcessor::setNonRealtime(offline);
        const ScopedLock lock(getCallbackLock());
        for(auto& s:slots) if(s.plugin && !s.dead) s.plugin->setNonRealtime(offline);
    }

    //==============================================================================
    // Message thread. The new plugin is fully prepared before the audio thread can see it.
    void replace(int i, Slot next)
    {
        if(next.plugin)
        {
            next.plugin->addListener(this);
            next.latency=next.plugin->getLatencySamples();
        }
        for(;;)
        {
            Setup want; bool on;
            { const ScopedLock lock(getCallbackLock()); want=config; on=active; }
            if(next.plugin)
            {
                if(on && next.ready!=want){prime(*next.plugin,want);next.ready=want;next.wide=wideBuffer(*next.plugin,want);}
                if(!on && next.ready.rate>0){next.plugin->releaseResources();next.ready={};}
            }
            const ScopedLock lock(getCallbackLock());
            if(on!=active || want!=config) continue;
            std::swap(slots[i],next);
            if(i%4==0) rings[i/4].audio.clear();
            wet[i].setCurrentAndTargetValue(bypass[i] && bypass[i]->get()?0.f:1.f);
            break;
        }
        reported&=~(1u<<i);
        if(next.plugin && next.dead) abandon(next.plugin);
        else if(next.plugin)
        {
            detach(*next.plugin);
            next.plugin->releaseResources();
        }
        refreshLatency();
        touch();
    }
    std::vector<Link> linksOf(int i)
    {
        std::vector<Link> copy(slots[i].links.size(),Link{0,0});
        const ScopedLock lock(getCallbackLock());
        std::copy(slots[i].links.begin(),slots[i].links.end(),copy.begin());
        return copy;
    }
    void setLinks(int i,std::vector<Link> links)
    {
        { const ScopedLock lock(getCallbackLock()); slots[i].links.swap(links); }
        touch();
    }
    // Tells the host that the project needs saving.
    void touch()
    {
        if(!restoring) updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    }

    //==============================================================================
    void findTypes(int i,const String& file,OwnedArray<PluginDescription>& found)
    {
        OwnedArray<PluginDescription> all;
        guard.beginLoading(i,file);
        formats.getFormat(0)->findAllTypesForFile(all,file);
        guard.endLoading();
        for(auto* d:all)
            if(d->isInstrument==(i%4==0) && !d->name.equalsIgnoreCase("Palladium"))
                found.add(new PluginDescription(*d));
    }
    // `saved` is a slot from a project. `pick` chooses one plugin from a file that holds several.
    // Automatic loads skip plugins that crashed. A load the user asks for always goes ahead.
    bool load(int i,String file,const XmlElement* saved=nullptr,const PluginDescription* pick=nullptr,bool automatic=false)
    {
        auto fail=[&](const String& why)
        {
            status=why;
            if(saved)
            {
                Slot empty;
                empty.lost=std::make_shared<XmlElement>(*saved);
                empty.lost->setAttribute("index",i);
                empty.why=why;
                replace(i,std::move(empty));
            }
            return false;
        };
        if(File::createFileWithoutCheckingPath(file).getFileNameWithoutExtension().equalsIgnoreCase("Palladium"))
            return fail("Cannot host Palladium inside itself");

        PluginDescription wanted;
        if(saved)
            if(auto* d=saved->getChildByName("PLUGIN")) wanted.loadFromXml(*d);
        if(automatic)
        {
            file=findMoved(file);
            if(CrashGuard::isBlocked(file))
                return fail(lostName(*saved)+" was skipped because it crashed. Click its slot to try again");
        }
        else CrashGuard::unblock(file);

        OwnedArray<PluginDescription> list;
        if(pick) list.add(new PluginDescription(*pick));
        else findTypes(i,file,list);
        if(wanted.uniqueId!=0)
        {
            auto same=[&](const PluginDescription* d){return d->uniqueId==wanted.uniqueId;};
            if(std::any_of(list.begin(),list.end(),same))
                for(int k=list.size();--k>=0;) if(!same(list[k])) list.remove(k);
        }
        String error;
        for(auto* d:list)
        {
            guard.beginLoading(i,file);
            const ScopeGuard done{[&]{guard.endLoading();}};
            Setup now;
            { const ScopedLock lock(getCallbackLock()); now=config; }
            auto fresh=formats.createPluginInstance(*d,now.rate>0?now.rate:44100.,now.block>0?now.block:512,error);
            if(!fresh) continue;
            Plugin p(fresh.release(),palladiumDelete);
            if(!setLayout(*p,i%4!=0)){error="Unsupported stereo layout";continue;}

            Slot next;
            next.plugin=p;
            int dropped=0;
            if(saved)
            {
                next.saved=std::make_shared<XmlElement>(*saved);
                MemoryBlock data;
                if(data.fromBase64Encoding(saved->getStringAttribute("state")) && data.getSize())
                {
                    p->setStateInformation(data.getData(),(int)data.getSize());
                    next.settling=10;
                }
                for(auto* m:saved->getChildWithTagNameIterator("link"))
                {
                    const int k=m->getIntAttribute("k",-1), a=findParameter(*p,*m);
                    if(!isPositiveAndBelow(k,numControls) || a<0){++dropped;continue;}
                    // Start in step with the control. The plugin's own saved value must win here.
                    next.links.push_back({k,a,controls[k]->get(),(float)m->getDoubleAttribute("lo",0),
                        (float)m->getDoubleAttribute("hi",1),(float)m->getDoubleAttribute("curve",0)});
                }
            }
            guard.startTrial(i,roundToInt(10*(now.rate>0?now.rate:44100.)));
            replace(i,std::move(next));
            status=p->getName()+" loaded";
            if(dropped) status<<". "<<dropped<<(dropped==1?" macro link":" macro links")<<" no longer match and were removed";
            return true;
        }
        return fail(error.isNotEmpty()?error
            :saved?lostName(*saved)+" was not found"
            :"Choose a compatible VST3 "+String(i%4?"effect":"instrument"));
    }
    static String lostName(const XmlElement& saved)
    {
        if(auto* d=saved.getChildByName("PLUGIN")) return d->getStringAttribute("name");
        return File::createFileWithoutCheckingPath(saved.getStringAttribute("path")).getFileNameWithoutExtension();
    }

    //==============================================================================
    void processBlock(AudioBuffer<float>& out, MidiBuffer& midi) override {render(out,midi,false);}
    void processBlockBypassed(AudioBuffer<float>& out, MidiBuffer& midi) override {render(out,midi,true);}

    //==============================================================================
    void getStateInformation(MemoryBlock& dest) override
    {
        {
            const ScopedLock lock(stateLock);
            if(pending.getSize()){dest=pending;return;}
        }
        auto fresh=std::make_shared<MemoryBlock>();
        const bool ok=onMessageThread([this,fresh]{writeState(*fresh);},10000);
        const ScopedLock lock(stateLock);
        if(ok) lastState=*fresh;
        dest=lastState;
    }
    void setStateInformation(const void* data,int size) override
    {
        auto root=std::shared_ptr<XmlElement>(getXmlFromBinary(data,size));
        if(!root || !root->hasTagName("Palladium")) return;
        int serial;
        {
            const ScopedLock lock(stateLock);
            pending.replaceAll(data,(size_t)size);
            lastState=pending;
            serial=++stateSerial;
        }
        onMessageThread([this,root,serial]
        {
            { const ScopedLock lock(stateLock); if(serial!=stateSerial) return; }
            restore(*root);
            const ScopedLock lock(stateLock);
            if(serial==stateSerial) pending.reset();
        },5000);
    }

    const String getName() const override {return "Palladium";}
    bool acceptsMidi() const override {return true;}
    bool producesMidi() const override {return false;}
    double getTailLengthSeconds() const override {return 10;}
    // One preset that always stands for the current settings. Hosts keep those settings with it in
    // the project. Selecting it must change nothing, because some hosts do so after restoring.
    // It is not shown in the editor, and with a single preset JUCE adds no parameter for it.
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const String getProgramName(int i) override {return i==0?"Default":String();}
    void changeProgramName(int,const String&) override {}
    bool hasEditor() const override {return true;}
    AudioProcessorEditor* createEditor() override;

    // Runs ten times a second on the message thread, with or without an editor.
    void timerCallback() override
    {
        if(restoring) return;
        buryCrashed();
        refreshLatency();
        for(auto& s:slots) if(s.settling>0) --s.settling;
        if(edited.exchange(false)) touch();
        if(const int c=learned.exchange(-1);c>=0)
        {
            status=controlName(c)+" now follows "+ccName(cc[c].load());
            touch();
        }
        if(const auto bad=faults.exchange(0u)&~reported)
        {
            reported|=bad;
            for(int i=0;i<16;++i) if((bad>>i&1) && slots[i].plugin)
                status=slotName(i)+" ("+slots[i].plugin->getName()+") sent invalid audio, so it is being silenced";
        }
    }
    static String ccName(int source)
    {
        return source<0?String():"CC "+String(source%128)+" on channel "+String(source/128);
    }

private:
    struct Head final : AudioPlayHead
    {
        AudioPlayHead* host=nullptr;
        int offset=0;
        double rate=44100;
        // Later sub-blocks must not report the position of the first one.
        Optional<PositionInfo> getPosition() const override
        {
            if(!host) return {};
            auto p=host->getPosition();
            if(!p || offset==0 || !p->getIsPlaying()) return p;
            const double seconds=offset/rate;
            if(auto v=p->getTimeInSamples()) p->setTimeInSamples(*v+offset);
            if(auto v=p->getTimeInSeconds()) p->setTimeInSeconds(*v+seconds);
            if(auto v=p->getPpqPosition()) if(auto bpm=p->getBpm()) p->setPpqPosition(*v+seconds* *bpm/60);
            return p;
        }
    };
    struct Ring {AudioBuffer<float> audio{2,1};int pos=0;};
    struct Life {CriticalSection lock;bool alive=true;};

    Setup config;
    bool active=false;
    AudioBuffer<float> temp,dry,path;
    MidiBuffer feed,events;
    SmoothedValue<float> smooth[numControls],trim[4],wet[16],master;
    Ring rings[4];
    int latency=0;
    Head head;
    std::bitset<128> held[16];
    bool wasBypassed=false;
    std::atomic<bool> panic{false},edited{false};
    std::atomic<int> learned{-1};
    std::atomic<uint32> faults{0},crashed{0};
    uint32 reported=0;
    bool restoring=false;
    CrashGuard guard;
    std::shared_ptr<Life> life=std::make_shared<Life>();
    CriticalSection stateLock;
    MemoryBlock pending,lastState;
    int stateSerial=0;

    // Never call this with a lock held.
    bool onMessageThread(std::function<void()> job,int timeout)
    {
        auto* mm=MessageManager::getInstance();
        if(mm->isThisTheMessageThread() || mm->currentThreadHasLockedMessageManager()){job();return true;}
        auto done=std::make_shared<WaitableEvent>();
        if(!MessageManager::callAsync([job=std::move(job),done,life=life]
            {
                { const ScopedLock lock(life->lock); if(life->alive) job(); }
                done->signal();
            })) return false;
        return done->wait(timeout);
    }
    void prime(AudioPluginInstance& p,const Setup& s)
    {
        p.releaseResources();
        p.setNonRealtime(isNonRealtime());
        p.setRateAndBufferSizeDetails(s.rate,s.block);
        p.prepareToPlay(s.rate,s.block);
    }
    // Only the main bus has to be stereo. Extra outputs and side chains keep the state the plugin
    // gave them. Some plugins, Quentin among them, write to all their outputs even when a host
    // has switched them off, and crash because there is no memory behind them.
    static bool setLayout(AudioPluginInstance& p,bool effect)
    {
        auto fits=[&]{return p.getChannelCountOfBus(false,0)==2 && (!effect || p.getChannelCountOfBus(true,0)==2);};
        auto layout=p.getBusesLayout();
        if(layout.outputBuses.isEmpty() || (effect && layout.inputBuses.isEmpty())) return false;
        layout.outputBuses.set(0,AudioChannelSet::stereo());
        if(effect) layout.inputBuses.set(0,AudioChannelSet::stereo());
        if(p.setBusesLayout(layout) && fits()) return true;
        for(int b=1;b<layout.outputBuses.size();++b) layout.outputBuses.set(b,AudioChannelSet::disabled());
        for(int b=effect;b<layout.inputBuses.size();++b) layout.inputBuses.set(b,AudioChannelSet::disabled());
        return p.setBusesLayout(layout) && fits();
    }
    static int channelsOf(const AudioPluginInstance& p){return jmax(p.getTotalNumInputChannels(),p.getTotalNumOutputChannels());}
    static AudioBuffer<float> wideBuffer(const AudioPluginInstance& p,const Setup& s)
    {
        const int channels=channelsOf(p);
        return channels>2?AudioBuffer<float>(channels,s.block):AudioBuffer<float>();
    }
    // A crashed plugin may still hold locks, so even deleting it could hang. It is left in memory.
    void abandon(Plugin p)
    {
        detach(*p);
        static auto* graves=new std::vector<Plugin>;
        graves->push_back(std::move(p));
    }
    // Turns plugins that crashed while playing into missing ones, which keep their saved settings.
    void buryCrashed()
    {
        for(int i=0;i<16;++i)
        {
            if(!(crashed.load()>>i&1)) continue;
            crashed.fetch_and(~(1u<<i));
            auto& s=slots[i];
            if(!s.plugin || !s.dead) continue;
            const auto d=describe(*s.plugin);
            Slot next;
            next.lost=s.saved?std::make_shared<XmlElement>(*s.saved):std::make_shared<XmlElement>("slot");
            next.lost->setAttribute("index",i);
            next.lost->setAttribute("path",d.fileOrIdentifier);
            next.lost->deleteAllChildElementsWithTagName("link");
            next.lost->deleteAllChildElementsWithTagName("PLUGIN");
            writeLinks(i,*next.lost);
            next.lost->addChildElement(d.createXml().release());
            next.why="crashed";
            replace(i,std::move(next));
            status=slotName(i)+": "+d.name+" crashed and was switched off. Click its slot to load it again";
        }
    }
    void prepareHosted()
    {
        buryCrashed();
        for(;;)
        {
            int i=0; Setup want; Plugin p;
            {
                const ScopedLock lock(getCallbackLock());
                if(!active) break;
                while(i<16 && (!slots[i].plugin || slots[i].dead || slots[i].ready==config)) ++i;
                if(i==16) break;
                p=slots[i].plugin; want=config;
                slots[i].ready={};
            }
            prime(*p,want);
            auto wide=wideBuffer(*p,want);
            bool stopped;
            {
                const ScopedLock lock(getCallbackLock());
                stopped=!active;
                if(!stopped && slots[i].plugin==p){slots[i].ready=want;std::swap(slots[i].wide,wide);}
            }
            if(stopped){p->releaseResources();break;}
        }
        refreshLatency();
    }
    void detach(AudioPluginInstance& p){p.removeListener(this);p.setPlayHead(nullptr);}

    // Every ear is delayed to match the slowest one. Bypassed effects still count towards the
    // total so that toggling them does not change what the host has to compensate.
    void refreshLatency()
    {
        int each[16]{},total=0;
        for(int e=0;e<4;++e)
        {
            if(!slots[4*e].plugin) continue;
            int sum=0;
            for(int j=0;j<4;++j) if(auto p=slots[4*e+j].plugin)
                sum+=each[4*e+j]=jlimit(0,1<<18,p->getLatencySamples());
            total=jmax(total,sum);
        }
        bool same=total==latency;
        for(int i=0;i<16;++i) same=same && each[i]==slots[i].latency;
        if(!same)
        {
            Ring fresh[4];
            if(total!=latency) for(auto& r:fresh){r.audio.setSize(2,total+1);r.audio.clear();}
            const ScopedLock lock(getCallbackLock());
            for(int i=0;i<16;++i) slots[i].latency=each[i];
            if(total!=latency) for(int e=0;e<4;++e) std::swap(rings[e],fresh[e]);
            latency=total;
        }
        if(!restoring && total!=getLatencySamples()) setLatencySamples(total);
    }

    //==============================================================================
    void settle()
    {
        for(int i=0;i<numControls;++i) smooth[i].setCurrentAndTargetValue(controls[i]->get());
        aimTrims();
        for(auto& s:trim) s.setCurrentAndTargetValue(s.getTargetValue());
        for(int i=0;i<16;++i) wet[i].setCurrentAndTargetValue(bypass[i] && bypass[i]->get()?0.f:1.f);
        master.setCurrentAndTargetValue(1.f);
    }
    void aimTrims()
    {
        bool anySolo=false;
        for(auto* s:solo) anySolo=anySolo || s->get();
        for(int e=0;e<4;++e)
            trim[e].setTargetValue(mute[e]->get() || (anySolo && !solo[e]->get()) ? 0.f
                : Decibels::decibelsToGain(level[e]->get(),-60.f));
    }
    void releaseHeldNotes()
    {
        for(int c=0;c<16;++c)
        {
            if(held[c].any())
                for(int n=0;n<128;++n) if(held[c][(size_t)n]) feed.addEvent(MidiMessage::noteOff(c+1,n),0);
            held[c].reset();
            feed.addEvent(MidiMessage::controllerEvent(c+1,64,0),0);
            feed.addEvent(MidiMessage::allNotesOff(c+1),0);
        }
    }
    void routeMidi(const MidiBuffer& midi,bool bypassed)
    {
        feed.clear();
        if(panic.exchange(false) || (bypassed && !wasBypassed)) releaseHeldNotes();
        wasBypassed=bypassed;
        for(const auto m:midi)
        {
            // Raw bytes: building a MidiMessage would allocate for long sysex.
            const int type=m.data[0]&0xf0, channel=m.data[0]&15;
            if(type==0xb0 && m.numBytes>=3 && m.data[1]<120)
            {
                const int source=(channel+1)*128+m.data[1];
                if(const int c=learning.load();isPositiveAndBelow(c,numControls))
                {
                    for(auto& other:cc) if(other.load()==source) other.store(-1);
                    cc[c].store(source);
                    learning.store(-1);
                    learned.store(c);
                }
                bool taken=false;
                for(int c=0;c<numControls;++c) if(cc[c].load()==source)
                {
                    taken=true;
                    const float v=m.data[2]/127.f;
                    if(controls[c]->get()!=v) controls[c]->setValueNotifyingHost(v);
                }
                if(taken) continue;
            }
            if(m.numBytes>=3 && (type==0x90 || type==0x80))
            {
                const bool on=type==0x90 && m.data[2]>0;
                if(on && bypassed) continue;
                held[channel][(size_t)(m.data[1]&127)]=on;
            }
            feed.addEvent(m.data,m.numBytes,m.samplePosition);
        }
    }
    static bool isFinite(const AudioBuffer<float>& b)
    {
        uint32 bad=0;
        for(int c=0;c<b.getNumChannels();++c)
        {
            auto* s=b.getReadPointer(c);
            for(int t=0;t<b.getNumSamples();++t)
                bad|=(uint32)((std::bit_cast<uint32>(s[t])&0x7f800000u)==0x7f800000u);
        }
        return bad==0;
    }
    void play(int i,AudioBuffer<float>& audio,int start,const float* now)
    {
        auto& s=slots[i];
        if(!s.plugin || s.dead || s.ready!=config) return;
        auto& mix=wet[i];
        const int n=audio.getNumSamples();
        if(i%4)
        {
            mix.setTargetValue(bypass[i]->get()?0.f:1.f);
            if(!mix.isSmoothing() && mix.getTargetValue()==0.f) return;
        }
        auto& p=*s.plugin;
        const bool wide=channelsOf(p)>2;
        if(wide && channelsOf(p)!=s.wide.getNumChannels()) return;
        for(auto& l:s.links)
        {
            const float v=now[l.knob];
            if(std::abs(v-l.last)<=1.0e-6f) continue;
            if(auto* a=p.getParameters()[l.param]) a->setValue(l.map(v));
            l.last=v;
        }
        const bool blend=mix.isSmoothing();
        if(blend) for(int c=0;c<2;++c) dry.copyFrom(c,0,audio,c,0,n);
        events.clear();
        if(i%4==0 || p.acceptsMidi()) events.addEvents(feed,start,n,-start);
        p.setPlayHead(head.host?&head:nullptr);
        if(wide)
        {
            s.wide.setSize(s.wide.getNumChannels(),n,false,false,true);     // never allocates: n<=block
            s.wide.clear();
            for(int c=0;c<2;++c) s.wide.copyFrom(c,0,audio,c,0,n);
        }
        const bool watched=guard.enter(i,n);
        const bool alive=runsCleanly(p,wide?s.wide:audio,events);
        if(watched) guard.leave();
        if(!alive)
        {
            s.dead=true;
            s.ready={};
            crashed.fetch_or(1u<<i);
            audio.clear();
            return;
        }
        if(wide) for(int c=0;c<2;++c) audio.copyFrom(c,0,s.wide,c,0,n);
        if(!isFinite(audio)){audio.clear();faults.fetch_or(1u<<i);}
        if(blend) for(int t=0;t<n;++t)
        {
            const float w=mix.getNextValue();
            for(int c=0;c<2;++c)
                audio.setSample(c,t,w*audio.getSample(c,t)+(1-w)*dry.getSample(c,t));
        }
    }
    void delay(int e,AudioBuffer<float>& audio)
    {
        int own=0;
        for(int j=0;j<4;++j)
            if(auto& s=slots[4*e+j];s.plugin && s.ready==config && wet[4*e+j].getTargetValue()>0) own+=s.latency;
        auto& r=rings[e];
        const int size=r.audio.getNumSamples(), back=jlimit(0,size-1,latency-own);
        if(size<2) return;
        for(int t=0;t<audio.getNumSamples();++t)
        {
            const int from=r.pos>=back?r.pos-back:r.pos-back+size;
            for(int c=0;c<2;++c)
            {
                r.audio.setSample(c,r.pos,audio.getSample(c,t));
                audio.setSample(c,t,r.audio.getSample(c,from));
            }
            if(++r.pos==size) r.pos=0;
        }
    }
    void render(AudioBuffer<float>& out,MidiBuffer& midi,bool bypassed)
    {
        ScopedNoDenormals noDenormals;
        out.clear();
        if(!active || out.getNumChannels()<2){midi.clear();return;}
        routeMidi(midi,bypassed);
        midi.clear();
        bool used[numControls]{};
        for(auto& s:slots) for(auto& l:s.links) used[l.knob]=true;
        for(int i=0;i<numControls;++i) smooth[i].setTargetValue(controls[i]->get());
        aimTrims();
        master.setTargetValue(bypassed?0.f:1.f);
        head.host=getPlayHead();
        head.rate=config.rate;
        const int total=out.getNumSamples();
        for(int start=0,n=0;start<total;start+=n)
        {
            bool moving=false;
            for(int i=0;i<numControls;++i) moving=moving || (used[i] && smooth[i].isSmoothing());
            n=jmin(moving?jmin(stepSize,config.block):config.block,total-start);
            head.offset=start;
            float now[numControls];
            for(int i=0;i<2;++i)
            {
                auto* w=path.getWritePointer(i);
                for(int t=0;t<n;++t) w[t]=smooth[i].getNextValue();
                now[i]=smooth[i].getCurrentValue();
            }
            for(int i=2;i<numControls;++i) now[i]=smooth[i].skip(n);
            for(int e=0;e<4;++e)
            {
                if(!slots[4*e].plugin){trim[e].skip(n);continue;}
                AudioBuffer<float> audio(temp.getArrayOfWritePointers(),2,n);
                audio.clear();
                for(int j=0;j<4;++j) play(4*e+j,audio,start,now);
                delay(e,audio);
                auto *u=path.getReadPointer(0), *v=path.getReadPointer(1);
                for(int t=0;t<n;++t)
                {
                    const float gain=trim[e].getNextValue()*std::sqrt((e&1?u[t]:1-u[t])*(e&2?v[t]:1-v[t]));
                    for(int c=0;c<2;++c) out.addSample(c,start+t,gain*audio.getSample(c,t));
                }
            }
        }
        if(master.isSmoothing() || master.getTargetValue()!=1.f) master.applyGain(out,total);
        head.host=nullptr;
    }

    //==============================================================================
    static int findParameter(AudioPluginInstance& p,const XmlElement& link)
    {
        auto& params=p.getParameters();
        const int a=link.getIntAttribute("a",-1);
        if(!link.hasAttribute("id")) return isPositiveAndBelow(a,params.size())?a:-1;   // saved by 0.1.0
        const auto id=link.getStringAttribute("id");
        if(isPositiveAndBelow(a,params.size()) && parameterKey(params[a])==id) return a;
        for(auto* q:params) if(parameterKey(q)==id) return q->getParameterIndex();
        return -1;
    }
    // On Linux JUCE names the library deep inside a plugin's folder, but only opens the folder.
    static PluginDescription describe(const AudioPluginInstance& p)
    {
        auto d=p.getPluginDescription();
        d.fileOrIdentifier=outerPath(d.fileOrIdentifier);
        return d;
    }
    static String outerPath(const String& file)
    {
        if(file.endsWithIgnoreCase(".vst3")) return file;
        const int end=file.replaceCharacter('\\','/').toLowerCase().lastIndexOf(".vst3/");
        return end<0?file:file.substring(0,end+5);
    }
    // Projects store full paths. Look for the same file in the usual folders if it has moved.
    String findMoved(const String& file)
    {
        if(File::isAbsolutePath(file) && File(file).exists()) return file;
        // The project may come from another system, with the other kind of slash.
        const auto wanted=file.replaceCharacter('\\','/').fromLastOccurrenceOf("/",false,false);
        auto* format=formats.getFormat(0);
        for(auto& f:format->searchPathsForPlugins(format->getDefaultLocationsToSearch(),true))
            if(File::createFileWithoutCheckingPath(f).getFileName().equalsIgnoreCase(wanted)) return f;
        return file;
    }
    void writeLinks(int i,XmlElement& e)
    {
        for(auto& l:linksOf(i))
        {
            auto* param=slots[i].plugin->getParameters()[l.param];
            if(!param) continue;
            auto* m=e.createNewChildElement("link");
            m->setAttribute("k",l.knob); m->setAttribute("a",l.param);
            m->setAttribute("id",parameterKey(param));
            m->setAttribute("lo",l.lo); m->setAttribute("hi",l.hi); m->setAttribute("curve",l.curve);
        }
    }
    void writeState(MemoryBlock& dest)
    {
        buryCrashed();
        XmlElement root("Palladium");
        root.setAttribute("version",2);
        for(int i=0;i<numControls;++i)
        {
            root.setAttribute("v"+String(i),controls[i]->get());
            if(cc[i].load()>=0) root.setAttribute("cc"+String(i),cc[i].load());
        }
        for(auto* q:getParameters()) if(q->getParameterIndex()>=numControls)
            root.setAttribute("p_"+static_cast<AudioProcessorParameterWithID*>(q)->paramID,q->getValue());
        for(int i=0;i<16;++i)
        {
            auto& s=slots[i];
            if(!s.plugin)
            {
                if(s.lost) root.addChildElement(new XmlElement(*s.lost));
                continue;
            }
            auto p=s.plugin;
            auto* e=root.createNewChildElement("slot");
            const auto d=describe(*p);
            e->setAttribute("index",i);
            e->setAttribute("path",d.fileOrIdentifier);
            // Some plugins take in their settings in the background, once the message loop runs again.
            // Until then they would report unfinished ones, so save those they were given.
            if(s.settling>0 && s.saved) e->setAttribute("state",s.saved->getStringAttribute("state"));
            else
            {
                MemoryBlock data;
                p->getStateInformation(data);
                e->setAttribute("state",data.toBase64Encoding());
            }
            writeLinks(i,*e);
            e->addChildElement(d.createXml().release());
            s.saved=std::make_shared<XmlElement>(*e);
        }
        copyXmlToBinary(root,dest);
    }
    void restore(const XmlElement& root)
    {
        StringArray trouble;
        int count=0;
        {
            const ScopedValueSetter<bool> busy(restoring,true);
            for(int i=0;i<16;++i) replace(i,{});
            for(int i=0;i<numControls;++i)
            {
                controls[i]->setValueNotifyingHost(jlimit(0.f,1.f,(float)root.getDoubleAttribute("v"+String(i),i<2?.5:0.)));
                cc[i].store(root.getIntAttribute("cc"+String(i),-1));
            }
            for(auto* q:getParameters()) if(q->getParameterIndex()>=numControls)
                q->setValueNotifyingHost(jlimit(0.f,1.f,(float)root.getDoubleAttribute(
                    "p_"+static_cast<AudioProcessorParameterWithID*>(q)->paramID,q->getDefaultValue())));
            // Jump to the restored values. Gliding there would drag linked parameters along.
            { const ScopedLock lock(getCallbackLock()); settle(); }
            for(auto* e:root.getChildWithTagNameIterator("slot"))
            {
                const int i=e->getIntAttribute("index",-1);
                if(!isPositiveAndBelow(i,16)) continue;
                if(load(i,e->getStringAttribute("path"),e,nullptr,true)) ++count;
                else trouble.add(slotName(i)+": "+status);
            }
        }
        status=!trouble.isEmpty()?trouble.joinIntoString("   /   ")
            :count?String(count)+(count==1?" plugin restored":" plugins restored"):String();
        edited=false;
        refreshLatency();
    }

    // Edits made inside a hosted plugin also need saving. These can arrive on any thread.
    void audioProcessorParameterChanged(AudioProcessor*,int,float) override {}
    void audioProcessorChanged(AudioProcessor*,const ChangeDetails& d) override {if(d.nonParameterStateChanged) edited=true;}
    void audioProcessorParameterChangeGestureEnd(AudioProcessor*,int) override {edited=true;}
};
