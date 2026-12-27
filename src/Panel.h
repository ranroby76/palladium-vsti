#pragma once
#include <BinaryData.h>
#include "MidiLink.h"

struct Iron final : LookAndFeel_V4
{
    void drawButtonBackground(Graphics& g, Button& b, const Colour&, bool hover, bool down) override
    {
        float w=(float)b.getWidth()-1, h=(float)b.getHeight()-1;
        Path plate;
        plate.startNewSubPath(8,1); plate.lineTo(w-8,1);
        plate.lineTo(w,h*.5f); plate.lineTo(w-8,h);
        plate.lineTo(8,h); plate.lineTo(1,h*.5f); plate.closeSubPath();
        ColourGradient enamel(Colour(down?0xff150609:hover?0xff782734:0xff393135),0,1,
                              Colour(0xff0b090c),0,h,false);
        enamel.addColour(.55,Colour(hover?0xff46121d:0xff161316));
        g.setGradientFill(enamel);
        g.fillPath(plate);
        ColourGradient silver(Colour(0xff6b5f60),1,0,Colour(0xff67585b),w,0,false);
        silver.addColour(.18,Colour(0xffe7dcd4));
        silver.addColour(.50,Colour(0xff867375));
        silver.addColour(.82,Colour(0xffdfd2ca));
        g.setGradientFill(silver);
        g.strokePath(plate,PathStrokeType(hover?1.7f:1.f));
        for(float x:{8.f,w-7})
        {
            Path gem;
            gem.addQuadrilateral(x,h*.5f-4,x+2.5f,h*.5f,x,h*.5f+4,x-2.5f,h*.5f);
            g.setColour(Colour(hover?0xffff6252:0xffb3a19a));
            g.fillPath(gem);
        }
    }
    void drawButtonText(Graphics& g,TextButton& b,bool hover,bool down) override
    {
        g.setFont(Font(FontOptions("Georgia",15.f,Font::plain)));
        g.setColour(hover?Colours::white:b.findColour(TextButton::textColourOffId));
        g.drawFittedText(b.getButtonText(),b.getLocalBounds().reduced(14,1).translated(0,down?1:0),
                         Justification::centred,1,.8f);
    }
    void drawRotarySlider(Graphics& g,int x,int y,int w,int h,float value,
                          float start,float end,Slider&) override
    {
        auto p=Rectangle<float>((float)x,(float)y,(float)w,(float)h).getCentre();
        float angle=start+value*(end-start);
        auto at=[&](float t,float radius){return p.getPointOnCircumference(radius,t);};
        for(int i=0;i<=28;i++)
        {
            float a=start+(end-start)*i/28.f;
            g.setColour(Colour(a<=angle?0xffff6556:0xff837471));
            g.drawLine(Line<float>(at(a,32),at(a,i%7?34:37)),1.3f);
        }
        auto disc=[&](float radius,ColourGradient grad){
            g.setGradientFill(grad);
            g.fillEllipse(p.x-radius,p.y-radius,2*radius,2*radius);
        };
        disc(30,ColourGradient(Colour(0xff151317),p.translated(0,-30),Colour(0xffa69a92),p.translated(0,30),false));
        ColourGradient rim(Colour(0xfffaf2df),p.translated(-16,-22),Colour(0xff655c58),p.translated(16,22),false);
        rim.addColour(.43,Colour(0xff54494b));
        rim.addColour(.75,Colour(0xffd1bfb2));
        disc(27,rim);
        disc(24,ColourGradient(Colour(0xff514447),p.translated(-10,-14),Colour(0xff09080a),p.translated(0,17),true));
        g.setColour(Colour(0xffaa9891));
        g.drawEllipse(p.x-18,p.y-18,36,36,.7f);
        g.setColour(Colour(0xffff5148));
        g.drawLine(Line<float>(at(angle,11),at(angle,24)),3);
        g.setColour(Colour(0xffffeee5));
        g.drawLine(Line<float>(at(angle,13),at(angle,22)),1);
    }
};

struct Window final : DocumentWindow
{
    Rack::Plugin plugin;
    explicit Window(Rack::Plugin p):DocumentWindow(p->getName(),Colours::black,closeButton),plugin(p)
    {
        setUsingNativeTitleBar(true);
        auto* editor=p->createEditorIfNeeded();
        if(!editor) editor=new GenericAudioProcessorEditor(*p);
        setContentOwned(editor,true);
        centreWithSize(getWidth(),getHeight());
        setVisible(true);
    }
    ~Window() override { clearContentComponent(); }
    void closeButtonPressed() override { setVisible(false); }
};

struct Panel final : Component, Timer
{
    Rack& r;
    Iron iron;
    Image art=ImageCache::getFromMemory(BinaryData::Guardians_png,BinaryData::Guardians_pngSize)
        .rescaled(816,544,Graphics::highResamplingQuality);
    float lastX=-1, lastY=-1;
    String lastStatus;
    Image crest=ImageCache::getFromMemory(BinaryData::Crest_png,BinaryData::Crest_pngSize);
    // Exclude the black padding around the supplied gold lettering.
    Image fanan=ImageCache::getFromMemory(BinaryData::fanan_logo_png,BinaryData::fanan_logo_pngSize)
        .getClippedImage({18,30,399,109}).rescaled(194,53,Graphics::highResamplingQuality);
    Image title=crest.getClippedImage({0,180,1536,288}).rescaled(316,55,Graphics::highResamplingQuality);
    Image ornament=crest.getClippedImage({0,650,1536,236}).rescaled(330,39,Graphics::highResamplingQuality);
    Image cathedral=ImageCache::getFromMemory(BinaryData::Cathedral_png,BinaryData::Cathedral_pngSize)
        .rescaled(192,264,Graphics::highResamplingQuality);
    static Rectangle<int> rackBounds(int ear) {return {ear%2?1072:16,ear<2?44:319,192,264};}
    TextButton buttons[16];
    MacroDial knobs[8];
    LearnGesture learn;
    Image wall=ImageCache::getFromMemory(BinaryData::Wall_png,BinaryData::Wall_pngSize)
        .rescaled(160,120,Graphics::highResamplingQuality);
    std::unique_ptr<SliderParameterAttachment> bindings[8];
    std::unique_ptr<Window> windows[16];
    std::unique_ptr<FileChooser> chooser;
    Rectangle<float> pad{466,160,348,314};
    Colour colours[4]{Colour(0xffff8374),Colour(0xffebc593),Colour(0xffd1b4ec),Colour(0xff9dccdf)};
    bool moving=false;
    int drag=-1;
    Point<int> pointer;
    explicit Panel(Rack& rack):r(rack)
    {
        setLookAndFeel(&iron);
        setSize(1280,752);
        for(int i=0;i<16;++i)
        {
            int e=i/4;
            auto& b=buttons[i];
            addAndMakeVisible(b);
            auto frame=rackBounds(e);
            b.setBounds(frame.getX()+25,frame.getY()+108+35*(i%4),142,31);
            b.setColour(TextButton::buttonColourId,Colour(0xff1e2732));
            b.setColour(TextButton::textColourOffId,i%4?Colours::white:colours[e]);
            b.onClick=[this,i]{click(i);};
        }
        for(int k=0;k<8;++k)
        {
            auto& s=knobs[k];
            addAndMakeVisible(s);
            s.setBounds(38+160*k,613,84,80);
            s.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(Slider::NoTextBox,false,0,0);
            s.setColour(Slider::rotarySliderFillColourId,colours[k/2]);
            bindings[k]=std::make_unique<SliderParameterAttachment>(*r.controls[k+2],s);
        }
        timerCallback();
        startTimerHz(30);
    }
    ~Panel() override { stopTimer(); learn.stop(); setLookAndFeel(nullptr); }
    void timerCallback() override
    {
        for(int i=0;i<16;++i)
        {
            Rack::Plugin p;
            { const ScopedLock lock(r.getCallbackLock()); p=r.slots[i].plugin; }
            if(windows[i] && windows[i]->plugin!=p) windows[i].reset();
            buttons[i].setButtonText(p?p->getName():i%4?"+   FX "+String(i%4):"+   Instrument");
        }

        pollLearn();
        float u=r.controls[0]->get(), v=r.controls[1]->get();
        if(u!=lastX || v!=lastY)
        {
            lastX=u; lastY=v;
            repaint(pad.expanded(43).getSmallestIntegerContainer());
            for(int i=0;i<4;++i) repaint(rackBounds(i).withTrimmedTop(67).withHeight(41));
        }
        if(lastStatus!=r.status)
        {
            lastStatus=r.status;
            repaint(0,715,getWidth(),37);
        }
    }
    void browse(int i)
    {
        chooser=std::make_unique<FileChooser>("Select VST3",File("C:\\Program Files\\Common Files\\VST3"),"*.vst3");
        chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles|
            FileBrowserComponent::canSelectDirectories,[this,i](const FileChooser& f){
                auto file=f.getResult();
                if(file.hasFileExtension("vst3")) r.load(i,file.getFullPathName());
            });
    }
    void click(int i)
    {
        Rack::Plugin p;
        { const ScopedLock lock(r.getCallbackLock()); p=r.slots[i].plugin; }
        if(!p){browse(i);return;}
        PopupMenu menu;
        menu.addItem(1,"Open editor");
        menu.addItem(2,"Replace");
        menu.addItem(3,"Remove");
        menu.addItem(4,"Clear macro links");
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(buttons+i),
            [self=SafePointer<Panel>(this),p,i](int id){
                if(!self || !id) return;
                auto& rack=self->r;
                { const ScopedLock lock(rack.getCallbackLock());
                  if(rack.slots[i].plugin!=p) return;
                  if(id==4) rack.slots[i].links.clear(); }
                auto& w=self->windows[i];
                if(id==1)
                {
                    if(!w || w->plugin!=p) w=std::make_unique<Window>(p);
                    w->setVisible(true); w->toFront(true);
                }
                if(id==2) self->browse(i);
                if(id==3){w.reset();rack.replace(i,{});}
            });
    }
    void link(int i,int k)
    {
        Rack::Plugin p;
        { const ScopedLock lock(r.getCallbackLock()); p=r.slots[i].plugin; }
        if(!p) return;
        PopupMenu menu;
        auto& params=p->getParameters();
        for(int a=0;a<params.size();++a)
            if(params[a]->isAutomatable()) menu.addItem(a+1,String(a+1)+"   "+params[a]->getName(70));
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(buttons+i),
            [self=SafePointer<Panel>(this),p,i,k](int id){
                if(!self || !id) return;
                self->assign(i,k,p,id-1);
            });
    }
    void assign(int i,int k,Rack::Plugin p,int a)
    {
        if(!p || !isPositiveAndBelow(a,p->getParameters().size()))return;
        auto* param=p->getParameters()[a];
        if(!param->isAutomatable())
        {r.status="This control cannot be automated";return;}
        auto label=param->getName(46);
        {
            const ScopedLock lock(r.getCallbackLock());
            auto& s=r.slots[i];
            if(s.plugin!=p)return;
            std::erase_if(s.links,[a](auto l){return l.param==a;});
            s.links.push_back({k+2,a,r.controls[k+2]->get()});
        }
        r.status="Macro "+String(k+1)+"  /  "+p->getName()+"  /  "+label;
        r.updateHostDisplay(AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
        repaint();
    }
    void pollLearn()
    {
        if(!learn.target)return;
        auto& w=windows[learn.slot];
        if(!w || !w->isShowing() || w->plugin!=learn.target ||
           Time::getMillisecondCounterHiRes()>learn.until)
        {
            learn.stop();
            r.status="MIDI LINK cancelled";
            repaint();
            return;
        }
        if(int a=learn.touched.load();a>=0)
        {
            auto p=learn.target;
            int i=learn.slot,k=learn.macro;
            learn.stop();
            assign(i,k,p,a);
            repaint();
        }
    }
    void dropOnEditor(int i,int k,AudioProcessorEditor& editor,Point<int> point)
    {
        auto p=windows[i]->plugin;
        int a=palladiumFindControl(editor,point);
        if(isPositiveAndBelow(a,p->getParameters().size()))
        {
            assign(i,k,p,a);
            return;
        }
        learn.arm(p,i,k);
        r.status="Macro "+String(k+1)+"   /   Move the control in "+p->getName()+" within 15 seconds, or click MIDI LINK to cancel";
    }
    void dropLink(Point<int> screen,int k)
    {
        auto& d=Desktop::getInstance();
        for(int n=d.getNumComponents();--n>=0;)
        {
            auto* top=d.getComponent(n);
            if(!top->isShowing() || !top->getScreenBounds().contains(screen))continue;
            for(int i=0;i<16;++i)
                if(auto* w=windows[i].get();w && w==top)
                    if(auto* editor=dynamic_cast<AudioProcessorEditor*>(w->getContentComponent()))
                    {
                        auto pt=editor->getLocalPoint(nullptr,screen);
                        if(editor->getLocalBounds().contains(pt))
                        {
                            dropOnEditor(i,k,*editor,pt);
                            return;
                        }
                    }
            if(top==getTopLevelComponent())break;
        }
        auto local=getLocalPoint(nullptr,screen);
        for(int i=0;i<16;++i)
            if(buttons[i].getBounds().contains(local))
            {
                r.status="Choose a loaded plugin and select a parameter";
                link(i,k);
                return;
            }
        r.status="Drag MIDI LINK onto a control in an open editor or onto a loaded plugin";
    }
    int getControlParameterIndex(Component& c)
    {
        for(int k=0;k<8;k++) if(&c==&knobs[k])return k+2;
        return -1;
    }
    Rectangle<int> handle(int k) const {return {15+k*160,686,130,22};}
    Rectangle<int> tab(int k) const {return {111+k*160,637,49,33};}
    void mouseDown(const MouseEvent& e) override
    {
        if(learn.target)
        {
            learn.stop();
            r.status="MIDI LINK cancelled";
            repaint();
            return;
        }
        moving=pad.expanded(9).contains(e.position);
        if(moving) for(int i=0;i<2;++i) r.controls[i]->beginChangeGesture();
        for(int k=0;k<8;++k)
            if(tab(k).contains(e.getPosition()) || handle(k).contains(e.getPosition()))
            {
                drag=k;
                setMouseCursor(MouseCursor::CrosshairCursor);
                r.status="Macro "+String(k+1)+"   /   Drop on an editor control or a loaded plugin";
            }
        mouseDrag(e);
    }
    void mouseDrag(const MouseEvent& e) override
    {
        pointer=e.getPosition();
        if(moving)
        {
            r.controls[0]->setValueNotifyingHost(jlimit(0.f,1.f,(e.position.x-pad.getX())/pad.getWidth()));
            r.controls[1]->setValueNotifyingHost(jlimit(0.f,1.f,(e.position.y-pad.getY())/pad.getHeight()));
        }
        if(drag>=0) repaint();
    }
    void mouseUp(const MouseEvent& e) override
    {
        if(moving) for(int i=0;i<2;++i) r.controls[i]->endChangeGesture();
        moving=false;
        int k=std::exchange(drag,-1);
        setMouseCursor(MouseCursor::NormalCursor);
        if(k>=0)dropLink(e.getScreenPosition(),k);
        repaint();
    }
    static void drawJewel(Graphics& g, int x, int y, Colour colour)
    {
        Graphics::ScopedSaveState state(g);
        g.setOrigin(x+96,y+42);
        Path stone;
        stone.startNewSubPath(0,-9);
        stone.quadraticTo(10,0,0,9);
        stone.quadraticTo(-10,0,0,-9);
        stone.closeSubPath();
        auto shade=colour.withMultipliedSaturation(1.45f).darker(1.2f);
        g.setGradientFill(ColourGradient(colour,-2,-4,shade,3,4,false));
        g.fillPath(stone);
        g.setColour(shade.darker());
        g.strokePath(stone,PathStrokeType(.7f));
        Path facet;
        facet.addQuadrilateral(0,-6,2.7f,0,0,6,-2.7f,0);
        g.setGradientFill(ColourGradient(colour.brighter(),0,-5,shade,1,5,false));
        g.fillPath(facet);
        g.setColour(colour);
        g.drawLine(0,6,4,0,.9f);
        g.setColour(Colours::white.withAlpha(.85f));
        g.drawLine(-3,-1,0,-7,.85f);
    }
    void paint(Graphics& g) override
    {
        g.drawImageAt(art,232,54);
        auto silver=Colour(0xffe0d0c1);
        auto line=Colour(0xff655352);
        auto font=[](float h){return Font(FontOptions("Georgia",h,Font::plain));};
        constexpr int gap=20, middleY=28;
        const int left=(getWidth()-fanan.getWidth()-gap-title.getWidth())/2;
        g.drawImageAt(fanan,left,middleY-fanan.getHeight()/2);
        g.drawImageAt(title,left+fanan.getWidth()+gap,middleY-title.getHeight()/2);
        const int inset=(left-ornament.getWidth())/2;
        g.drawImageAt(ornament,inset,middleY-ornament.getHeight()/2);
        g.drawImageAt(ornament,getWidth()-inset-ornament.getWidth(),middleY-ornament.getHeight()/2);
        float u=r.controls[0]->get(),v=r.controls[1]->get();
        auto pos=pad.getRelativePoint(u,v);
        g.setGradientFill(ColourGradient(Colour(0xff44111c),pos,Colour(0xff09060b),pos.translated(240,0),true));
        g.fillRect(pad);
        for(int i=0;i<4;i++)
        {
            auto frame=rackBounds(i);
            int x=frame.getX(),y=frame.getY();
            g.drawImageAt(cathedral,x,y);
            auto c=colours[i];
            drawJewel(g,x,y,c);
            float gain=std::sqrt((i&1?u:1-u)*(i&2?v:1-v));
            g.setColour(c);
            g.setFont(font(18));
            g.drawText("SLOT  "+String::charToString(65+i),x+30,y+70,76,27,Justification::centredLeft);
            g.setFont(15.f);
            g.drawText(String(roundToInt(gain*100))+"%",x+104,y+70,57,27,Justification::centredRight);
            g.setColour(line);
            g.fillRect(x+30,y+99,132,2);
            g.setColour(c);
            g.fillRect(x+30,y+99,roundToInt(132*gain),2);
            auto corner=pad.getRelativePoint(float(i%2),float(i/2));
            g.setColour(c.withAlpha(.4f));
            g.drawLine(Line<float>(corner,pos),.9f);
            g.setColour(c);
            g.fillEllipse(corner.x-4,corner.y-4,8,8);
        }
        g.setColour(silver.withAlpha(.2f));
        for(int i=1;i<16;i++) for(int j=1;j<16;j++){
            auto p=pad.getRelativePoint(i/16.f,j/16.f);
            g.fillEllipse(p.x-1,p.y-1,2,2);
        }
        auto centre=pad.getCentre();
        for(int i=0;i<12;i++){
            auto p=centre.getPointOnCircumference(63.f,i*MathConstants<float>::pi/6);
            g.drawEllipse(p.x-63,p.y-63,126,126,.65f);
        }
        for(float radius:{63.f,126.f,131.f})
            g.drawEllipse(centre.x-radius,centre.y-radius,2*radius,2*radius,.8f);
        g.drawLine(pos.x,pad.getY(),pos.x,pad.getBottom());
        g.drawLine(pad.getX(),pos.y,pad.getRight(),pos.y);
        g.setGradientFill(ColourGradient(Colour(0xffff3027),pos,Colour(0x00ff0000),pos.translated(42,0),true));
        g.fillEllipse(pos.x-42,pos.y-42,84,84);
        g.setGradientFill(ColourGradient(Colours::white,pos.translated(-4,-5),Colour(0xff850010),pos.translated(7,6),true));
        g.fillEllipse(pos.x-11,pos.y-11,22,22);
        g.setColour(silver);
        g.drawEllipse(pos.x-12,pos.y-12,24,24,1.6f);
        for(int k=0;k<8;++k)
        {
            g.drawImageAt(wall,160*k,596);
            auto area=tab(k);
            bool active=drag==k || learn.macro==k;
            auto box=area.withTrimmedRight(1).withLeft(area.getX()-22).toFloat().reduced(.5f);
            g.setGradientFill(ColourGradient(Colour(0xfff8e7d3),0,637,Colour(0xff726569),0,670,false));
            g.fillRoundedRectangle(box,16);
            g.setGradientFill(ColourGradient(Colour(active?0xffed5449:0xff62262d),0,638,
                                            Colour(active?0xff820b16:0xff19090d),0,668,false));
            g.fillRoundedRectangle(box.reduced(1.5f),15);
            g.setColour(active?Colours::white:Colour(0xffffe9d4));
            g.setFont(Font(FontOptions("Segoe UI",12.f,Font::bold)));
            g.drawText("MIDI",area.translated(-1,-6),Justification::centred);
            g.drawText("LINK",area.translated(-1,6),Justification::centred);
            g.setColour(Colour(0xe0090809));
            g.fillRoundedRectangle(handle(k).reduced(20,1).toFloat(),4);
            g.setFont(font(14));
            g.setColour(active?Colours::salmon:silver);
            g.drawText("MACRO   "+String(k+1),handle(k),Justification::centred);
        }
        g.setColour(Colour(0xffc2aba6));
        g.setFont(14.f);
        g.drawText(r.status.isEmpty()?"Drag MIDI LINK onto an open plugin control or a loaded plugin":r.status,10,717,1260,26,Justification::centred);
    }
    void paintOverChildren(Graphics& g) override
    {
        if(drag<0) return;
        g.setColour(colours[drag/2]);
        g.drawLine(Line<float>(tab(drag).getCentre().toFloat(),pointer.toFloat()),2);
    }
};
#include "AssignmentSign.h"
#include "Manual.h"

struct PalladiumEditor final : AudioProcessorEditor
{
    Panel panel;
    AssignmentSign sign{panel};
    GothicPill manual{"Manual"};
    std::unique_ptr<ManualWindow> book;
    explicit PalladiumEditor(Rack& rack) : AudioProcessorEditor(rack), panel(rack)
    {
        setOpaque(true);
        addAndMakeVisible(panel);
        addAndMakeVisible(sign);
        addAndMakeVisible(manual);
        manual.setBounds(1136,12,122,36);
        manual.onClick=[this]{
            if(!book) book=std::make_unique<ManualWindow>(panel);
            book->open();
        };
        setSize(panel.getWidth(), panel.getHeight());
    }

    void resized() override
    {
        // Keep the host canvas fixed. JUCE maps pointer events through this same transform.
        constexpr float scale = 0.85f;
        const auto centre = getLocalBounds().toFloat().getCentre();
        sign.setBounds(96,663,516,79);
        panel.setTransform(AffineTransform::scale(scale).translated(
            centre.x - panel.getWidth() * scale * 0.5f,
            centre.y - panel.getHeight() * scale * 0.5f));
    }

    // The rack and wall artwork occlude these figures without affecting hit testing.
    Image shadows=ImageCache::getFromMemory(BinaryData::Lurkers_png,BinaryData::Lurkers_pngSize)
        .rescaled(502,752,Graphics::highResamplingQuality);

    void paint(Graphics& g) override
    {
        g.fillAll(Colours::black);
        g.setOpacity(0.48f);
        g.drawImage(shadows,-90,0,251,752,0,0,251,752);
        g.drawImage(shadows,getWidth()-169,0,251,752,251,0,251,752);
    }
    int getControlParameterIndex(Component& c) override { return panel.getControlParameterIndex(c); }
};
AudioProcessorEditor* Rack::createEditor(){return new PalladiumEditor(*this);}
AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new Rack();}



