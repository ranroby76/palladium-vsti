#include <juce_audio_utils/juce_audio_utils.h>
using namespace juce;
struct Fixture final : AudioProcessor
{
    AudioParameterFloat *tone,*level;
    double phase=0; int note=-1;
    Fixture():AudioProcessor(BusesProperties().withOutput("Out",AudioChannelSet::stereo(),true))
    {
        addParameter(tone=new AudioParameterFloat(ParameterID{"tone",1},"Tone",0.f,1.f,.5f));
        addParameter(level=new AudioParameterFloat(ParameterID{"level",1},"Level",0.f,1.f,.25f));
    }
    const String getName() const override {return "Palladium Fixture";}
    void prepareToPlay(double,int) override {setLatencySamples(64);}     // as some plugins do, only now
    void releaseResources() override {}
    void processBlock(AudioBuffer<float>& b,MidiBuffer& m) override
    {
        for(const auto e:m){const auto x=e.getMessage();if(x.isNoteOn())note=x.getNoteNumber();else if(x.isNoteOff())note=-1;}
        for(int t=0;t<b.getNumSamples();++t)
        {
            phase+=.03+.05*tone->get();
            for(int c=0;c<b.getNumChannels();++c) b.setSample(c,t,note<0?0.f:level->get()*(float)std::sin(phase));
        }
    }
    bool acceptsMidi() const override {return true;}
    bool producesMidi() const override {return false;}
    double getTailLengthSeconds() const override {return 0;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override {return "One";}
    void changeProgramName(int,const String&) override {}
    void getStateInformation(MemoryBlock& d) override {MemoryOutputStream s(d,false);s.writeFloat(tone->get());s.writeFloat(level->get());}
    void setStateInformation(const void* d,int n) override
    {MemoryInputStream s(d,(size_t)n,false);tone->setValueNotifyingHost(s.readFloat());level->setValueNotifyingHost(s.readFloat());}
    bool hasEditor() const override {return true;}
    struct Editor final : AudioProcessorEditor
    {
        Slider tone,level; SliderParameterAttachment a,b;
        explicit Editor(Fixture& f):AudioProcessorEditor(f),a(*f.tone,tone),b(*f.level,level)
        {
            addAndMakeVisible(tone); tone.setSliderStyle(Slider::RotaryVerticalDrag); tone.setTextBoxStyle(Slider::NoTextBox,true,0,0);
            addAndMakeVisible(level); level.setSliderStyle(Slider::LinearHorizontal); level.setTextBoxStyle(Slider::NoTextBox,true,0,0);
            setSize(300,160);
        }
        void paint(Graphics& g) override {g.fillAll(Colours::darkslategrey);}
        void resized() override {tone.setBounds(20,40,80,80);level.setBounds(130,60,150,40);}     // link.cpp knows these places
    };
    AudioProcessorEditor* createEditor() override {return new Editor(*this);}
};
AudioProcessor* JUCE_CALLTYPE createPluginFilter() {return new Fixture;}
