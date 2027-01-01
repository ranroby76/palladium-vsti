#pragma once

// Range and response of one link. Setting From above To inverts it.
struct LinkEditor final : Component
{
    // The box is a desktop window and can outlive the panel, so it owns nothing.
    Component::SafePointer<Component> owner;
    Rack& rack;                                     // valid while owner is
    std::weak_ptr<AudioPluginInstance> plugin;
    int slot,param;
    Label names[3];
    Slider sliders[3];

    LinkEditor(Component& panel,Rack& r,int i,Rack::Plugin p,const Rack::Link& l):owner(&panel),rack(r),plugin(p),slot(i),param(l.param)
    {
        setSize(300,112);
        const char* text[]{"From","To","Curve"};
        const double value[]{l.lo*100,l.hi*100,l.curve*100};
        for(int k=0;k<3;++k)
        {
            addAndMakeVisible(names[k]);
            names[k].setText(text[k],dontSendNotification);
            names[k].setBounds(4,6+34*k,48,30);
            auto& s=sliders[k];
            addAndMakeVisible(s);
            s.setBounds(52,6+34*k,244,30);
            s.setSliderStyle(Slider::LinearHorizontal);
            s.setTextBoxStyle(Slider::TextBoxRight,false,58,22);
            s.setRange(k==2?-100:0,100,1);
            s.setColour(Slider::thumbColourId,Colour(0xffff6252));
            s.setTextValueSuffix(k==2?"":" %");
            s.setValue(value[k],dontSendNotification);
            s.setDoubleClickReturnValue(true,k==1?100:0);
            s.onValueChange=[this]{apply();};
        }
    }
    void paint(Graphics& g) override {g.fillAll(Colour(0xff17111a));}
    void apply()
    {
        if(!owner) return;
        const auto p=plugin.lock();
        if(!p || rack.slots[slot].plugin!=p) return;
        auto links=rack.linksOf(slot);
        for(auto& l:links) if(l.param==param)
        {
            l.lo=(float)sliders[0].getValue()/100;
            l.hi=(float)sliders[1].getValue()/100;
            l.curve=(float)sliders[2].getValue()/100;
            l.last=-1;
            rack.setLinks(slot,std::move(links));
            return;
        }
    }
};
