#pragma once
#include <BinaryData.h>
#include "MidiLink.h"
#include "Touch.h"
#include "LinkEditor.h"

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
    // The panel draws the track, because it also shows the pad position.
    void drawLinearSlider(Graphics& g,int,int y,int,int h,float pos,float,float,Slider::SliderStyle,Slider& s) override
    {
        const float mid=y+h*.5f;
        Path gem;
        gem.addQuadrilateral(pos,mid-6,pos+4,mid,pos,mid+6,pos-4,mid);
        g.setColour(Colour(0xff120d10));
        g.strokePath(gem,PathStrokeType(2.f));
        g.setColour(s.isMouseOverOrDragging()?Colour(0xffff6252):Colour(0xfff0e2d6));
        g.fillPath(gem);
    }
    int getSliderThumbRadius(Slider&) override {return 4;}
};

struct Window final : DocumentWindow
{
    Rack::Plugin plugin;
    // The window floats above the one that contains `opener`, so using Palladium does not hide it.
    Window(Rack::Plugin p,Component* opener):DocumentWindow(p->getName(),Colours::black,closeButton,false),plugin(p)
    {
        setUsingNativeTitleBar(true);
        setAssociatedComponent(opener);
        addToDesktop();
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
    LevelFader faders[4];
    LetterToggle mutes[4]{{"M",Colour(0xffff6252)},{"M",Colour(0xffff6252)},{"M",Colour(0xffff6252)},{"M",Colour(0xffff6252)}};
    LetterToggle solos[4]{{"S",Colour(0xffffd27a)},{"S",Colour(0xffffd27a)},{"S",Colour(0xffffd27a)},{"S",Colour(0xffffd27a)}};
    MacroDial knobs[8];
    LearnGesture learn;
    Touch touch{learn};
    std::unique_ptr<Ghost> ghost;
    Image wall=ImageCache::getFromMemory(BinaryData::Wall_png,BinaryData::Wall_pngSize)
        .rescaled(160,120,Graphics::highResamplingQuality);
    std::unique_ptr<SliderParameterAttachment> bindings[8],levelBindings[4];
    std::unique_ptr<ButtonParameterAttachment> muteBindings[4],soloBindings[4];
    std::unique_ptr<Window> windows[16];
    std::unique_ptr<FileChooser> chooser;
    Component::SafePointer<CallOutBox> rangeBox;
    Rectangle<float> pad{466,160,348,314};
    Colour colours[4]{Colour(0xffff8374),Colour(0xffebc593),Colour(0xffd1b4ec),Colour(0xff9dccdf)};
    bool moving=false;
    int drag=-1;                // index of the control being linked: 0 X, 1 Y, 2-9 macros
    int lastSources=0;
    float lastTrim[4]{-1,-1,-1,-1};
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
            s.onMenu=[this,k]{controlMenu(k+2);};
            s.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(Slider::NoTextBox,false,0,0);
            s.setColour(Slider::rotarySliderFillColourId,colours[k/2]);
            bindings[k]=std::make_unique<SliderParameterAttachment>(*r.controls[k+2],s);
        }
        for(int e=0;e<4;++e)
        {
            const auto frame=rackBounds(e);
            auto& f=faders[e];
            addAndMakeVisible(f);
            f.setBounds(frame.getX()+26,frame.getY()+93,140,14);
            f.setSliderStyle(Slider::LinearHorizontal);
            f.setTextBoxStyle(Slider::NoTextBox,false,0,0);
            levelBindings[e]=std::make_unique<SliderParameterAttachment>(*r.level[e],f);
            f.setDoubleClickReturnValue(true,0);
            f.onDrag=[this,e]{r.status="Slot "+Rack::letter(e)+" level   "+r.level[e]->getCurrentValueAsText()+" dB   /   Double-click for 0 dB";};
            addAndMakeVisible(mutes[e]); mutes[e].setBounds(frame.getX()+86,frame.getY()+75,17,17);
            addAndMakeVisible(solos[e]); solos[e].setBounds(frame.getX()+105,frame.getY()+75,17,17);
            muteBindings[e]=std::make_unique<ButtonParameterAttachment>(*r.mute[e],mutes[e]);
            soloBindings[e]=std::make_unique<ButtonParameterAttachment>(*r.solo[e],solos[e]);
        }
        touch.onMiss=[this]{askToMove();};
        timerCallback();
        startTimerHz(30);
    }
    ~Panel() override { stopTimer(); if(rangeBox) rangeBox->dismiss(); touch.cancel(); learn.stop(); r.learning=-1; setLookAndFeel(nullptr); }
    void timerCallback() override
    {
        for(int i=0;i<16;++i)
        {
            const auto p=r.slots[i].plugin;
            const auto& lost=r.slots[i].lost;
            if(windows[i] && windows[i]->plugin!=p) windows[i].reset();
            if(auto* mine=getPeer();mine && windows[i] && windows[i]->getPeer()
                && !palladiumFloatAbove(windows[i]->getPeer()->getNativeHandle(),mine->getNativeHandle())) windows[i].reset();
            buttons[i].setButtonText(p?p->getName():lost?"!   "+Rack::lostName(*lost):i%4?"+   FX "+String(i%4):"+   Instrument");
            buttons[i].setAlpha(p && r.bypass[i] && r.bypass[i]->get()?.45f:1.f);
        }

        pollLearn();
        float u=r.controls[0]->get(), v=r.controls[1]->get();
        if(u!=lastX || v!=lastY)
        {
            lastX=u; lastY=v;
            repaint(pad.expanded(43).getSmallestIntegerContainer());
            for(int i=0;i<4;++i) repaint(rackBounds(i).withTrimmedTop(67).withHeight(41));
        }
        bool redraw=false;
        for(int e=0;e<4;++e)
            if(const float t=faderFill(e);t!=lastTrim[e]){lastTrim[e]=t;redraw=true;}
        int sources=r.learning.load();
        for(auto& c:r.cc) sources=sources*31+c.load();
        if(sources!=lastSources){lastSources=sources;redraw=true;}
        if(redraw) repaint();
        if(lastStatus!=r.status)
        {
            lastStatus=r.status;
            repaint(0,715,getWidth(),37);
        }
    }
    float faderFill(int e) const
    {
        const bool others=std::any_of(std::begin(r.solo),std::end(r.solo),[](auto* s){return s->get();});
        if(r.mute[e]->get() || (others && !r.solo[e]->get())) return 0;
        return Decibels::decibelsToGain(r.level[e]->get(),-60.f);
    }
    void browse(int i,std::shared_ptr<XmlElement> saved={})
    {
        auto* format=r.formats.getFormat(0);
        const auto places=format->getDefaultLocationsToSearch();
        auto start=File::getSpecialLocation(File::globalApplicationsDirectory);
        for(int n=places.getNumPaths();--n>=0;)     // the folder for all users comes last
            if(places[n].getNumberOfChildFiles(File::findFilesAndDirectories,"*.vst3")>0){start=places[n];break;}
       #if JUCE_LINUX
        constexpr int kind=FileBrowserComponent::canSelectDirectories;  // a VST3 is a folder here
       #else
        constexpr int kind=FileBrowserComponent::canSelectFiles|FileBrowserComponent::canSelectDirectories;
       #endif
        chooser=std::make_unique<FileChooser>("Select VST3",start,"*.vst3");
        chooser->launchAsync(FileBrowserComponent::openMode|kind,[this,i,saved](const FileChooser& f){
                if(f.getResult()==File()) return;
                const auto file=bundleOf(f.getResult());
                if(file==File()){r.status="Choose a plugin whose name ends with .vst3";return;}
                if(saved) r.load(i,file.getFullPathName(),saved.get());
                else choosePlugin(i,file.getFullPathName());
            });
    }
    // The plugin that was chosen, also when the user picked something inside its bundle.
    static File bundleOf(File f)
    {
        File found;
        for(;f!=f.getParentDirectory();f=f.getParentDirectory()) if(f.hasFileExtension("vst3")) found=f;
        return found;
    }
    // Some files, such as plugin shells, hold several plugins.
    void choosePlugin(int i,const String& file)
    {
        auto found=std::make_shared<OwnedArray<PluginDescription>>();
        r.findTypes(i,file,*found);
        if(found->size()<2){r.load(i,file,nullptr,(*found)[0]);return;}
        PopupMenu menu;
        menu.addSectionHeader("Choose a plugin");
        for(int k=0;k<found->size();++k) menu.addItem(k+1,(*found)[k]->name);
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(buttons+i),
            [self=SafePointer<Panel>(this),found,i,file](int id){
                if(self && id) self->r.load(i,file,nullptr,(*found)[id-1]);
            });
    }
    void click(int i)
    {
        const auto p=r.slots[i].plugin;
        const auto lost=r.slots[i].lost;
        PopupMenu menu;
        if(lost)
        {
            menu.addSectionHeader(Rack::lostName(*lost)+" is not loaded. Its settings are kept in the project");
            menu.addItem(5,"Try again");
            menu.addItem(6,"Locate plugin...");
            menu.addItem(2,"Replace");
            menu.addItem(3,"Remove");
        }
        else if(p)
        {
            menu.addItem(1,"Open editor");
            menu.addItem(2,"Replace");
            menu.addItem(3,"Remove");
            if(r.bypass[i]) menu.addItem(7,"Bypass",true,r.bypass[i]->get());
            menu.addItem(4,"Clear macro links",!r.slots[i].links.empty());
        }
        else {browse(i);return;}
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(buttons+i),
            [self=SafePointer<Panel>(this),p,lost,i](int id){
                if(!self || !id) return;
                auto& rack=self->r;
                if(rack.slots[i].plugin!=p || rack.slots[i].lost!=lost) return;
                auto& w=self->windows[i];
                if(id==1)
                {
                    if(!w || w->plugin!=p) w=std::make_unique<Window>(p,self);
                    w->setVisible(true); w->toFront(true);
                }
                if(id==2) self->browse(i);
                if(id==3){w.reset();rack.replace(i,{});}
                if(id==4) rack.setLinks(i,{});
                if(id==5) rack.load(i,lost->getStringAttribute("path"),lost.get());
                if(id==6) self->browse(i,lost);
                if(id==7) toggle(*rack.bypass[i]);
            });
    }
    static void toggle(AudioParameterBool& p)
    {
        p.beginChangeGesture();
        p.setValueNotifyingHost(p.get()?0.f:1.f);
        p.endChangeGesture();
    }
    // Menu of one control: MIDI CC and the links it drives.
    void controlMenu(int c)
    {
        struct Target {int slot,param;Rack::Plugin plugin;};
        auto targets=std::make_shared<std::vector<Target>>();
        PopupMenu menu;
        menu.addSectionHeader(Rack::controlName(c));
        const int source=r.cc[c].load();
        menu.addItem(1,r.learning.load()==c?"Stop MIDI learn":"Learn MIDI CC");
        if(source>=0) menu.addItem(2,"Forget "+Rack::ccName(source));
        menu.addSeparator();
        for(int i=0;i<16;++i)
            for(auto& l:r.linksOf(i)) if(l.knob==c)
            {
                const auto p=r.slots[i].plugin;
                auto* param=p->getParameters()[l.param];
                if(!param) continue;
                const int id=100+10*(int)targets->size();
                targets->push_back({i,l.param,p});
                PopupMenu sub;
                sub.addItem(id,"Range and curve...");
                sub.addItem(id+1,"Invert",true,l.lo>l.hi);
                sub.addItem(id+2,"Remove link");
                menu.addSubMenu(Rack::slotName(i)+"   /   "+param->getName(40),sub);
            }
        if(targets->empty()) menu.addItem(3,"No links yet. Drag LINK onto a plugin",false);
        menu.showMenuAsync(PopupMenu::Options().withTargetScreenArea(localAreaToGlobal(sourceBounds(c))),
            [self=SafePointer<Panel>(this),targets,c](int id){
                if(!self || !id) return;
                auto& rack=self->r;
                if(id==1)
                {
                    const bool stop=rack.learning.load()==c;
                    rack.learning=stop?-1:c;
                    rack.status=stop?"MIDI learn cancelled":Rack::controlName(c)+"   /   Move a knob or fader on your MIDI controller";
                }
                if(id==2){rack.cc[c]=-1;rack.touch();rack.status=Rack::controlName(c)+" no longer follows MIDI";}
                if(id<100) return;
                const auto& t=(*targets)[(size_t)(id-100)/10];
                if(rack.slots[t.slot].plugin!=t.plugin) return;
                auto links=rack.linksOf(t.slot);
                auto it=std::find_if(links.begin(),links.end(),[&](auto& l){return l.param==t.param;});
                if(it==links.end()) return;
                if(id%10==0)
                {
                    self->rangeBox=&CallOutBox::launchAsynchronously(std::make_unique<LinkEditor>(*self,rack,t.slot,t.plugin,*it),
                        self->localAreaToGlobal(sourceBounds(c)),nullptr);
                    return;
                }
                if(id%10==1){std::swap(it->lo,it->hi);it->last=-1;}
                if(id%10==2) links.erase(it);
                rack.setLinks(t.slot,std::move(links));
            });
    }
    void link(int i,int k)
    {
        const auto p=r.slots[i].plugin;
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
        if(!p || r.slots[i].plugin!=p || !isPositiveAndBelow(a,p->getParameters().size()))return;
        auto* param=p->getParameters()[a];
        if(!param->isAutomatable())
        {r.status="This control cannot be automated";return;}
        auto links=r.linksOf(i);
        std::erase_if(links,[a](auto& l){return l.param==a;});
        links.push_back({k,a,r.controls[k]->get()});
        r.setLinks(i,std::move(links));
        r.status=Rack::controlName(k)+"  /  "+p->getName()+"  /  "+param->getName(46);
        repaint();
    }
    void pollLearn()
    {
        if(!learn.target || touch.isBusy())return;
        learn.isListening();
        auto& w=windows[learn.slot];
        if(!w || !w->isShowing() || w->plugin!=learn.target ||
           Time::getMillisecondCounterHiRes()>learn.until)
        {
            learn.stop();
            r.status="Link cancelled";
            repaint();
            return;
        }
        if(int a=learn.found();a>=0)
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
        if(windows[i]->getPeer() && touch.start(windows[i]->getPeer()->getNativeHandle()))
            r.status=Rack::controlName(k)+"   /   Looking for the control in "+p->getName();
        else askToMove();
    }
    // JUCE adds 2048 hidden parameters that only pass on MIDI controllers.
    static bool hasControls(AudioPluginInstance& p)
    {
        for(auto* a:p.getParameters())
            if(a!=p.getBypassParameter() && a->isAutomatable() && !a->getName(8).startsWith("MIDI CC")) return true;
        return false;
    }
    void askToMove()
    {
        if(learn.target && !hasControls(*learn.target))
        {
            r.status=learn.target->getName()+" does not offer any of its controls to other programs, so they cannot be linked";
            learn.stop();
        }
        else if(learn.target)
            r.status=Rack::controlName(learn.macro)+"   /   Move the control in "+learn.target->getName()+", or choose from its list, within 15 seconds. Click here to cancel";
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
        }
        auto local=getLocalPoint(nullptr,screen);
        for(int i=0;i<16;++i)
            if(buttons[i].getBounds().contains(local))
            {
                r.status="Choose a loaded plugin and select a parameter";
                link(i,k);
                return;
            }
        r.status="Drag LINK onto a control in an open editor or onto a loaded plugin";
    }
    int getControlParameterIndex(Component& c)
    {
        for(int k=0;k<8;k++) if(&c==&knobs[k])return k+2;
        return -1;
    }
    static Rectangle<int> handle(int k) {return {15+k*160,686,130,22};}
    static Rectangle<int> tab(int k) {return {111+k*160,637,49,33};}
    static Rectangle<int> chip(int c) {return {c?648:556,480,76,18};}
    static Rectangle<int> sourceBounds(int c) {return c<2?chip(c):tab(c-2);}
    static int controlAt(Point<int> p)
    {
        for(int c=0;c<Rack::numControls;++c)
            if(sourceBounds(c).contains(p) || (c>1 && handle(c-2).contains(p))) return c;
        return -1;
    }
    void mouseDown(const MouseEvent& e) override
    {
        if(learn.target || r.learning.load()>=0)
        {
            touch.cancel();
            learn.stop();
            r.learning=-1;
            r.status="Link cancelled";
            repaint();
            return;
        }
        const int c=controlAt(e.getPosition());
        if(e.mods.isPopupMenu())
        {
            if(c>=0) controlMenu(c);
            return;
        }
        moving=c<0 && pad.expanded(9).contains(e.position);
        if(moving) for(int i=0;i<2;++i) r.controls[i]->beginChangeGesture();
        if(c>=0)
        {
            drag=c;
            setMouseCursor(MouseCursor::CrosshairCursor);
            r.status=Rack::controlName(c)+"   /   Drop on an editor control or a loaded plugin";
        }
        mouseDrag(e);
    }
    // The knob of a macro, or the jewel of the pad for X and Y, at twice its size.
    Image controlPicture(int c)
    {
        if(c>1) return knobs[c-2].createComponentSnapshot(knobs[c-2].getLocalBounds(),true,2.f);
        Image image(Image::ARGB,112,112,true);
        Graphics g(image);
        const Point<float> p{56,56};
        g.setGradientFill(ColourGradient(Colours::white,p.translated(-14,-17),Colour(0xff850010),p.translated(24,20),true));
        g.fillEllipse(Rectangle<float>(76,76).withCentre(p));
        g.setColour(Colour(0xffe5d9d4));
        g.drawEllipse(Rectangle<float>(82,82).withCentre(p),5);
        return image;
    }
    // From two points, because JUCE leaves the scaling of a CLAP window out when it converts an area.
    Point<int> sizeOnScreen(Point<int> size) const
    {
        return (localPointToGlobal(size.toFloat())-localPointToGlobal(Point<float>())).roundToInt();
    }
    void mouseDrag(const MouseEvent& e) override
    {
        if(moving)
        {
            r.controls[0]->setValueNotifyingHost(jlimit(0.f,1.f,(e.position.x-pad.getX())/pad.getWidth()));
            r.controls[1]->setValueNotifyingHost(jlimit(0.f,1.f,(e.position.y-pad.getY())/pad.getHeight()));
        }
        if(drag>=0 && e.mouseWasDraggedSinceMouseDown())
        {
            if(!ghost)
            {
                const auto image=controlPicture(drag);
                const auto size=sizeOnScreen({image.getWidth()/2,image.getHeight()/2});
                ghost=std::make_unique<Ghost>(image,size.x,size.y);
            }
            ghost->follow(e.getScreenPosition());
        }
    }
    void mouseUp(const MouseEvent& e) override
    {
        if(moving) for(int i=0;i<2;++i) r.controls[i]->endChangeGesture();
        moving=false;
        int k=std::exchange(drag,-1);
        ghost.reset();
        setMouseCursor(MouseCursor::NormalCursor);
        if(k>=0)
        {
            if(e.mouseWasDraggedSinceMouseDown()) dropLink(e.getScreenPosition(),k);
            else {r.status={};controlMenu(k);}
        }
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
            g.setFont(font(15));
            g.drawText("SLOT "+Rack::letter(i),x+30,y+70,56,27,Justification::centredLeft);
            g.setFont(13.f);
            g.drawText(String(roundToInt(gain*100))+"%",x+122,y+70,40,27,Justification::centredRight);
            g.setColour(line);
            g.fillRect(x+30,y+99,132,2);
            g.setColour(c);
            g.fillRect(x+30,y+99,roundToInt(132*jmin(1.f,gain*faderFill(i))),2);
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
            bool active=drag==k+2 || learn.macro==k+2 || r.learning.load()==k+2;
            auto box=area.withTrimmedRight(1).withLeft(area.getX()-22).toFloat().reduced(.5f);
            g.setGradientFill(ColourGradient(Colour(0xfff8e7d3),0,637,Colour(0xff726569),0,670,false));
            g.fillRoundedRectangle(box,16);
            g.setGradientFill(ColourGradient(Colour(active?0xffed5449:0xff62262d),0,638,
                                            Colour(active?0xff820b16:0xff19090d),0,668,false));
            g.fillRoundedRectangle(box.reduced(1.5f),15);
            g.setColour(active?Colours::white:Colour(0xffffe9d4));
            g.setFont(Font(FontOptions("Segoe UI",12.f,Font::bold)));
            g.drawText("LINK",area.translated(-1,0),Justification::centred);
            g.setColour(Colour(0xe0090809));
            g.fillRoundedRectangle(handle(k).reduced(20,1).toFloat(),4);
            g.setFont(font(14));
            g.setColour(active?Colours::salmon:silver);
            const int source=r.cc[k+2].load();
            if(source>=0) g.setFont(font(12));
            g.drawText(source<0?"MACRO   "+String(k+1):"MACRO "+String(k+1)+"  CC"+String(source%128),handle(k),Justification::centred);
        }
        for(int c=0;c<2;++c)
        {
            const bool active=drag==c || learn.macro==c || r.learning.load()==c;
            const int source=r.cc[c].load();
            const auto box=chip(c).toFloat().reduced(.5f);
            g.setGradientFill(ColourGradient(Colour(0xfff8e7d3),0,box.getY(),Colour(0xff726569),0,box.getBottom(),false));
            g.fillRoundedRectangle(box,8);
            g.setGradientFill(ColourGradient(Colour(active?0xffed5449:0xff62262d),0,box.getY(),
                                            Colour(active?0xff820b16:0xff19090d),0,box.getBottom(),false));
            g.fillRoundedRectangle(box.reduced(1.5f),7);
            g.setColour(active?Colours::white:Colour(0xffffe9d4));
            g.setFont(Font(FontOptions("Segoe UI",12.f,Font::bold)));
            g.drawText(String(c?"Y ":"X ")+(source<0?String("LINK"):"CC"+String(source%128)),chip(c),Justification::centred);
        }
        g.setColour(Colour(0xffc2aba6));
        g.setFont(14.f);
        g.drawText(r.status.isEmpty()?"Drag LINK onto an open plugin control or a loaded plugin. Right-click a knob for MIDI learn":r.status,10,717,1260,26,Justification::centred);
    }
};
#include "AssignmentSign.h"
#include "Manual.h"
#include "WindowSize.h"

struct PalladiumEditor final : AudioProcessorEditor, private Timer
{
    Panel panel;
    AssignmentSign sign{panel};
    GothicPill manual{"Manual"}, size{"100%"};
    int percent=0, stored=0;    // current size, and the one in the file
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
        sign.setBounds(96,663,516,79);
        addAndMakeVisible(size);
        size.setBounds(1004,12,122,36);
        size.onClick=[this]{sizeMenu();};
        const int wanted=WindowSize::load();    // setting the limits already triggers a resize
        setResizable(true,true);
        setResizeLimits(baseWidth*WindowSize::smallest/100,baseHeight*WindowSize::smallest/100,
                        baseWidth*WindowSize::largest/100,baseHeight*WindowSize::largest/100);
        getConstrainer()->setFixedAspectRatio((double)baseWidth/baseHeight);
        setPercent(wanted);
        stopTimer();
        stored=percent;
    }
    ~PalladiumEditor() override {if(isTimerRunning()) timerCallback();}
    void setPercent(int p){setSize(roundToInt(baseWidth*p*.01f),roundToInt(baseHeight*p*.01f));}
    void sizeMenu()
    {
        PopupMenu menu;
        menu.addSectionHeader("Window size");
        for(int p:{50,75,100,125,150,175,200})
            menu.addItem(p,String(p)+"%"+(p==WindowSize::standard?"   (default)":p==WindowSize::smallest?"   (smallest)":""),true,p==percent);
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(size),
            [self=SafePointer<PalladiumEditor>(this)](int p){if(self && p) self->setPercent(p);});
    }
    // Saves the size once a drag has settled.
    void timerCallback() override
    {
        stopTimer();
        if(percent==stored) return;
        if(WindowSize::save(percent)) stored=percent;
        else panel.r.status="The window size could not be saved in "+WindowSize::file().getFullPathName();
    }
    static constexpr int baseWidth=1280, baseHeight=752;

    void resized() override
    {
        // Everything is laid out at the base size. JUCE maps pointer events through these transforms.
        const auto zoom=(float)getWidth()/baseWidth;
        percent=roundToInt(100*zoom);
        size.setButtonText(String(percent)+"%");
        startTimer(400);
        const auto grow=AffineTransform::scale(zoom);
        constexpr float scale=0.85f;
        panel.setTransform(AffineTransform::scale(scale).translated(
            (baseWidth-panel.getWidth()*scale)*.5f,(baseHeight-panel.getHeight()*scale)*.5f).followedBy(grow));
        sign.setTransform(grow);
        manual.setTransform(grow);
        size.setTransform(grow);
    }

    // The rack and wall artwork occlude these figures without affecting hit testing.
    Image shadows=ImageCache::getFromMemory(BinaryData::Lurkers_png,BinaryData::Lurkers_pngSize)
        .rescaled(502,752,Graphics::highResamplingQuality);

    void paint(Graphics& g) override
    {
        g.fillAll(Colours::black);
        g.addTransform(AffineTransform::scale((float)getWidth()/baseWidth));
        g.setOpacity(0.48f);
        g.drawImage(shadows,-90,0,251,752,0,0,251,752);
        g.drawImage(shadows,baseWidth-169,0,251,752,251,0,251,752);
    }
    int getControlParameterIndex(Component& c) override { return panel.getControlParameterIndex(c); }
};
AudioProcessorEditor* Rack::createEditor(){return new PalladiumEditor(*this);}
AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new Rack();}
