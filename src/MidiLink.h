#pragma once
// The editor owns the listener. Audio callbacks only publish an index.
struct LearnGesture final : AudioProcessorListener
{
    static constexpr int settleTime=120;    // ms
    Rack::Plugin target;
    int slot=-1, macro=-1;
    double until=0;
    ~LearnGesture() override { stop(); }
    void stop()
    {
        if(target) target->removeListener(this);
        target.reset();
        slot=macro=-1;
    }
    void arm(Rack::Plugin p,int i,int k)
    {
        stop();
        slot=i; macro=k; target=p;
        gesture.store(-1); change.store(-1); listening.store(false);
        const auto n=(size_t)p->getParameters().size();
        std::vector<std::atomic<char>> fresh(n);
        marks.swap(fresh);
        begin=Time::getMillisecondCounterHiRes()+settleTime;
        until=begin+15000;
        target->addListener(this);
    }
    // Parameters that change by themselves, such as meters, do so before the user touches anything.
    bool isListening()
    {
        if(target && Time::getMillisecondCounterHiRes()>=begin) listening.store(true);
        return listening.load();
    }
    // Some plugins change a parameter without announcing it with a gesture first.
    int found() const {const int g=gesture.load();return g>=0?g:change.load();}
    bool reacted(int index) const {return isPositiveAndBelow(index,(int)marks.size()) && marks[(size_t)index].load()==touchedMark;}
    void audioProcessorParameterChangeGestureBegin(AudioProcessor*,int index) override {note(index,gesture);}
    void audioProcessorParameterChanged(AudioProcessor*,int index,float) override {note(index,change);}
    void audioProcessorChanged(AudioProcessor*,const ChangeDetails&) override {}
private:
    static constexpr char restlessMark=1, touchedMark=2;
    std::vector<std::atomic<char>> marks;
    std::atomic<int> gesture{-1},change{-1};
    std::atomic<bool> listening{false};
    double begin=0;
    void note(int index,std::atomic<int>& first)
    {
        if(!isPositiveAndBelow(index,(int)marks.size())) return;
        auto& mark=marks[(size_t)index];
        if(!listening.load()){mark.store(restlessMark);return;}
        if(mark.load()==restlessMark) return;
        mark.store(touchedMark);
        int none=-1;
        first.compare_exchange_strong(none,index);
    }
};
int palladiumFindControl(AudioProcessorEditor&,Point<int>);

struct MacroDial final : Slider
{
    std::function<void()> onMenu;
    bool hitTest(int x,int y) override
    {
        return Point<float>((float)x,(float)y).getDistanceFrom(getLocalBounds().toFloat().getCentre())<=31.f;
    }
    void mouseDown(const MouseEvent& e) override
    {
        menu=e.mods.isPopupMenu();
        if(!menu) Slider::mouseDown(e);
        else if(onMenu) onMenu();
    }
    void mouseDrag(const MouseEvent& e) override {if(!menu)Slider::mouseDrag(e);}
    void mouseUp(const MouseEvent& e) override {if(!menu)Slider::mouseUp(e);}
private:
    bool menu=false;
};

struct LevelFader final : Slider
{
    std::function<void()> onDrag;
    void mouseDrag(const MouseEvent& e) override {Slider::mouseDrag(e);if(onDrag)onDrag();}
};

struct LetterToggle final : Button
{
    Colour lit;
    LetterToggle(const String& text,Colour c):Button(text),lit(c){setClickingTogglesState(true);}
    void paintButton(Graphics& g,bool hover,bool) override
    {
        const auto box=getLocalBounds().toFloat().reduced(1);
        const bool on=getToggleState();
        g.setColour(on?lit:Colour(0xff17111a));
        g.fillRoundedRectangle(box,3);
        g.setColour(hover?Colours::white:Colour(0xff9b8a83));
        g.drawRoundedRectangle(box,3,1);
        g.setColour(on?Colour(0xff160c0e):Colour(0xffd9cbc0));
        g.setFont(Font(FontOptions("Segoe UI",12.f,Font::bold)));
        g.drawText(getButtonText(),getLocalBounds(),Justification::centred);
    }
};
