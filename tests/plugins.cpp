// Runs one installed VST3 through its whole life inside the rack.
// Arguments: slot index (0 for an instrument, 1 for an effect) and the .vst3 file.
#include "../src/Palladium.cpp"
#include <thread>
struct Song final : AudioPlayHead
{
    int64 at=0;
    Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setTimeInSamples(at);i.setTimeInSeconds((double)at/48000);i.setBpm(120.);i.setPpqPosition((double)at/24000);
        i.setTimeSignature(TimeSignature{4,4});i.setIsPlaying(true);
        return i;
    }
};
static void finish(int code){fflush(stdout);std::_Exit(code);}
static void life(int slot,String file)
{
    auto rack=std::make_unique<Rack>(); auto& r=*rack;
    r.prepareToPlay(48000,512);
    if(!r.load(slot,file)){printf("REJECTED %s\n",r.status.toRawUTF8());finish(1);}
    auto params=r.slots[slot].plugin->getParameters();
    int target=0; while(target<params.size() && !params[target]->isAutomatable()) ++target;
    if(target<params.size()) r.setLinks(slot,{{2,target,r.controls[2]->get()}});
    std::unique_ptr<AudioProcessorEditor> editor(r.createEditor());

    Song song; r.setPlayHead(&song);
    std::atomic<int> stage{0}; std::atomic<bool> stop{false}; float peak=0;
    std::thread audio([&]{
        AudioBuffer<float> b(2,512);
        for(int i=0;!stop;++i)
        {
            MidiBuffer m;
            if(i%200==20) m.addEvent(MidiMessage::noteOn(1,60,.8f),0);
            if(i%200==150) m.addEvent(MidiMessage::noteOff(1,60),0);
            r.controls[2]->setValueNotifyingHost(.5f+.5f*std::sin((float)i*.05f));
            { const ScopedLock lock(r.getCallbackLock()); r.processBlock(b,m); }
            peak=jmax(peak,b.getMagnitude(0,512)); song.at+=512;
            Thread::sleep(2);
        }
    });
    std::thread host([&]{
        Thread::sleep(600);
        for(int i=0;i<20;++i){r.prepareToPlay(i%2?48000:44100,i%3?512:256);Thread::sleep(5);}
        stage=1;
        MemoryBlock d; r.getStateInformation(d); stage=2;
        r.setStateInformation(d.getData(),(int)d.getSize()); stage=3;
    });
    const auto until=Time::getMillisecondCounter()+50000;
    std::function<void()> poll=[&]{
        if(stage==3)
        {
            Timer::callAfterDelay(700,[&]{
                stop=true;host.join();audio.join();r.setPlayHead(nullptr);
                const bool ok=r.slots[slot].plugin!=nullptr;
                const auto text=r.status; const auto links=r.linksOf(slot).size(); const int late=r.getLatencySamples();
                editor.reset(); r.releaseResources(); r.replace(slot,{});
                printf("%s peak %.3f latency %d links %d '%s'\n",ok?"PASSED":"FAILED",peak,late,(int)links,text.toRawUTF8());
                fflush(stdout);
                Timer::callAfterDelay(300,[&,ok]{rack.reset();if(!ok)finish(2);MessageManager::getInstance()->stopDispatchLoop();});
            });
            return;
        }
        if(Time::getMillisecondCounter()>until){printf("STUCK at stage %d\n",(int)stage);finish(3);}
        Timer::callAfterDelay(20,poll);
    };
    poll();
    MessageManager::getInstance()->runDispatchLoop();
}
int main(int argc,char** argv)
{
    if(argc<3){puts("usage: palladium_plugins <slot> <file.vst3>");return 99;}
    {
        ScopedJuceInitialiser_GUI init;
        CrashGuard::folder=File::getSpecialLocation(File::tempDirectory).getChildFile("palladium-test-"+Uuid().toString());
        life(atoi(argv[1]),String(CharPointer_UTF8(argv[2])));
        CrashGuard::folder.deleteRecursively();
    }
    puts("clean exit");
}
