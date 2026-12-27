// The editor owns the listener. Audio callbacks only publish an index.
struct LearnGesture final : AudioProcessorListener
{
    Rack::Plugin target;
    std::atomic<int> touched{-1};
    int slot=-1, macro=-1;
    double until=0;
    ~LearnGesture() override { stop(); }
    void stop()
    {
        if(target) target->removeListener(this);
        target.reset();
        slot=macro=-1;
        touched.store(-1);
    }
    void arm(Rack::Plugin p,int i,int k)
    {
        stop();
        slot=i; macro=k; target=p;
        until=Time::getMillisecondCounterHiRes()+15000;
        target->addListener(this);
    }
    void audioProcessorParameterChangeGestureBegin(AudioProcessor*,int index) override
    {
        int none=-1;
        touched.compare_exchange_strong(none,index);
    }
    void audioProcessorParameterChanged(AudioProcessor*,int,float) override {}
    void audioProcessorChanged(AudioProcessor*,const ChangeDetails&) override {}
};
int palladiumFindControl(AudioProcessorEditor&,Point<int>);

struct MacroDial final : Slider
{
    bool hitTest(int x,int y) override
    {
        return Point<float>((float)x,(float)y).getDistanceFrom(getLocalBounds().toFloat().getCentre())<=31.f;
    }
};
