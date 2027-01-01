#pragma once
#include "MidiLink.h"
bool palladiumCursor(int& x,int& y);
bool palladiumIsOnTop(void* window,int x,int y);
bool palladiumFloatAbove(void* window,void* component);
void palladiumMouse(int x,int y,int button);

// Finds out which parameter belongs to the control under the cursor. VST3 has an interface to ask
// for it, but hardly any plugin offers it. So this nudges the control with a short press, lets
// LearnGesture see which parameter reacts, and puts the old values back.
struct Touch final : Timer
{
    LearnGesture& learn;
    std::function<void()> onMiss;       // nothing reacted
    explicit Touch(LearnGesture& l):learn(l) {}
    ~Touch() override {cancel();}

    // `learn` has just been armed for the plugin in this window. False if the cursor is elsewhere.
    bool start(void* nativeWindow)
    {
        cancel();
        window=nativeWindow;
        if(!palladiumCursor(x,y) || !palladiumIsOnTop(window,x,y)) return false;
        before.clear();
        for(auto* p:learn.target->getParameters()) before.push_back(p->getValue());
        step=0;
        startTimer(20);
        return true;
    }
    void cancel()
    {
        stopTimer();
        if(std::exchange(pressed,false)) palladiumMouse(x,y,-1);
    }
    bool isBusy() const {return isTimerRunning();}

private:
    void* window=nullptr;
    int x=0,y=0,step=0;
    bool pressed=false;
    std::vector<float> before;

    void timerCallback() override
    {
        if(!learn.target){cancel();return;}
        // Diagonal, so that it works for knobs and for sliders in either direction. It goes both
        // ways because a control at the end of its range only moves one way.
        static constexpr int path[]{0,2,5,8,3,-3,-8,-4,0};
        constexpr int press=LearnGesture::settleTime/20+1, release=press+(int)std::size(path), last=release+12;
        ++step;
        if(step<press) return;
        if(step==press)
        {
            if(!learn.isListening()){--step;return;}
            // Never click on anything but the plugin.
            if(!palladiumIsOnTop(window,x,y)){miss();return;}
            pressed=true;
            palladiumMouse(x,y,1);
        }
        else if(step<release) palladiumMouse(x+path[step-press],y-path[step-press],0);
        else if(step==release) cancelPress();
        else if(learn.found()>=0 && step>=release+3) finish();
        else if(step>last) miss();
    }
    void cancelPress(){if(std::exchange(pressed,false)) palladiumMouse(x,y,-1);}
    void miss(){cancel();if(onMiss) onMiss();}
    void finish()
    {
        stopTimer();
        auto& params=learn.target->getParameters();
        for(int i=0;i<jmin(params.size(),(int)before.size());++i)
            if(learn.reacted(i) && params[i]->getValue()!=before[(size_t)i]) params[i]->setValue(before[(size_t)i]);
    }
};

// A half-transparent copy of the control being linked, which follows the mouse during a drag.
// It has its own window so it can leave Palladium and float over the plugins.
struct Ghost final : Component
{
    Image picture;
    Ghost(Image image,int width,int height):picture(std::move(image))
    {
        setInterceptsMouseClicks(false,false);
        setAlwaysOnTop(true);
        setSize(width,height);
        addToDesktop(ComponentPeer::windowIsTemporary|ComponentPeer::windowIgnoresMouseClicks|ComponentPeer::windowIgnoresKeyPresses);
    }
    void follow(Point<int> mouse)
    {
        setCentrePosition(mouse);
        if(!isVisible()) setVisible(true);
    }
    void paint(Graphics& g) override
    {
        g.setOpacity(.5f);
        g.drawImage(picture,getLocalBounds().toFloat());
    }
};
