#pragma once

struct GothicPill final : TextButton
{
    explicit GothicPill(const String& text):TextButton(text) {}
    void paintButton(Graphics& g,bool hover,bool down) override
    {
        auto box=getLocalBounds().toFloat().reduced(1);
        float h=box.getHeight();
        ColourGradient metal(Colour(0xff71635f),0,0,Colour(0xff655456),0,h,false);
        metal.addColour(.18,Colour(0xffffeee0));
        metal.addColour(.53,Colour(0xff453c42));
        metal.addColour(.86,Colour(0xffd1bfb5));
        g.setGradientFill(metal);
        g.fillRoundedRectangle(box,h/2);
        g.setGradientFill(ColourGradient(Colour(down?0xff14090c:hover?0xff88313b:0xff47232b),0,3,
                                         Colour(0xff0e090c),0,h-2,false));
        g.fillRoundedRectangle(box.reduced(3),h/2-3);
        for(int x:{17,getWidth()-17})
            Panel::drawJewel(g,x-96,getHeight()/2-42,Colour(0xfffa5546));
        g.setColour(hover || hasKeyboardFocus(true)?Colours::white:Colour(0xfff8e5d1));
        g.setFont(Font(FontOptions("Georgia",17.f,Font::plain)));
        g.drawText(getButtonText(),getLocalBounds().translated(0,down?1:0),Justification::centred);
    }
};

struct ManualWindow final : Component
{
    struct Topic { const char* heading; const char* body; };
    struct Chapter { const char* tab; const char* title; Topic topics[3]; };
    inline static constexpr Chapter chapters[]={
        {"Welcome","Welcome to Palladium!",{
            {"A note from the Fanan team","We're glad you're here. Pick two sounds you love and hold a chord. Let's find out what happens in the space between them."},
            {"Try a piano and a pad","Click + Instrument in Slot A and choose a stereo VST3 piano. Load a soft synth in Slot B. Play a few notes and drag the red jewel along the top edge from A to B."},
            {"Make it yours","Pause halfway to hear both sounds. To resize Palladium, drag its bottom right corner or click the % button. Your size is remembered. Drag this window's title to move it aside."}}},
        {"Racks","Build your four slots",{
            {"Choose an instrument","Each slot holds one instrument and up to three effects. Click + Instrument and select a .vst3 file or bundle. Choose a stereo instrument, then play it from your MIDI keyboard or DAW."},
            {"Shape the sound","Click + FX 1 to load a stereo effect. Sound runs through FX 1, FX 2 and FX 3 in order before it reaches the XY mix. Empty FX positions pass the sound through."},
            {"Change a plugin","Click a loaded plugin to open its editor, replace, remove or bypass it. A plugin marked with ! could not be loaded. Its settings stay in the project until you locate, replace or remove it."}}},
        {"XY Pad","Blend with the XY pad",{
            {"Follow the corners","A and B sit at the top. C and D sit at the bottom. Drag the red jewel to a corner to isolate that slot, or move along an edge to blend just the two slots on that side."},
            {"Balance the slots","Each percentage is the gain the pad gives a slot, 50% each at the centre. Drag the small gem under a slot's name to set its level. M mutes the slot and S plays it on its own."},
            {"Keep the notes ringing","All four instruments receive the same MIDI, even when you cannot hear them. Hold a chord as you move. In a DAW, record the X and Y automation lanes to repeat the movement."}}},
        {"Links","Connect your controls",{
            {"Drag a LINK tab","Open a plugin's editor and drag LINK from a macro, X or Y onto a control. The control twitches and returns while Palladium identifies it. Or drop LINK on the plugin's name and pick from the list."},
            {"Set the range","Right-click a knob or click its LINK tab to change the range and curve of each link, invert it or remove it. One control can drive many parameters. Each parameter follows one control."},
            {"Use your MIDI controller","Right-click a knob, or click X LINK or Y LINK, and choose Learn MIDI CC. Then move a knob or fader on your controller. Loaded plugins stop receiving that CC while it is in use."}}},
        {"Saving","Keep your links",{
            {"Save Links","The hanging silver sign saves your links and their ranges in a .pmap file. Save your DAW project to keep the instruments, effects, settings, control positions and learned MIDI CCs."},
            {"Load Links","Load the same plugins into the same slots first. A compatible file replaces the current links across all four slots. If a required plugin or parameter is missing, your current links stay intact."},
            {"Clear links","Click a loaded plugin and choose Clear macro links to clear just that plugin. Forget All asks for confirmation before removing every link. Your plugins and saved files stay in place."}}}
    };
    Panel& panel;
    Image pillar=ImageCache::getFromMemory(BinaryData::Cathedral_png,BinaryData::Cathedral_pngSize)
        .getClippedImage({0,0,129,1448}).rescaled(34,506,Graphics::highResamplingQuality);
    TextButton tabs[5];
    GothicPill close{"Close"};
    ComponentDragger dragger;
    ComponentBoundsConstrainer limits;
    int page=0;
    explicit ManualWindow(Panel& p):panel(p)
    {
        setName("Palladium Manual");
        setSize(710,506);
        setOpaque(true);
        setWantsKeyboardFocus(true);
        setLookAndFeel(&panel.iron);
        limits.setMinimumOnscreenAmounts(50,100,50,100);
        for(int i=0;i<5;++i)
        {
            auto& b=tabs[i];
            addAndMakeVisible(b);
            b.setBounds(38+i*127,83,126,32);
            b.setButtonText(chapters[i].tab);
            b.onClick=[this,i]{showPage(i);};
        }
        addAndMakeVisible(close);
        close.setBounds(574,21,96,35);
        close.onClick=[this]{setVisible(false);};
        showPage(0);
    }
    ~ManualWindow() override {removeFromDesktop();setLookAndFeel(nullptr);}
    void showPage(int i)
    {
        page=jlimit(0,4,i);
        for(int j=0;j<5;++j)
            tabs[j].setColour(TextButton::textColourOffId,Colour(j==page?0xffff9e83:0xffe4d5c8));
        repaint();
    }
    void open()
    {
        if(!isOnDesktop())addToDesktop(ComponentPeer::windowHasDropShadow);
        if(!isVisible())
        {
            showPage(0);
            auto area=Desktop::getInstance().getDisplays().getDisplayForRect(panel.getScreenBounds());
            auto bounds=panel.getScreenBounds().withSizeKeepingCentre(getWidth(),getHeight());
            setBounds(area?bounds.constrainedWithin(area->userArea):bounds);
        }
        setVisible(true);
        toFront(true);
        grabKeyboardFocus();
    }
    void userTriedToCloseWindow() override {setVisible(false);}
    bool keyPressed(const KeyPress& key) override
    {
        if(key==KeyPress::escapeKey)setVisible(false);
        else if(key==KeyPress::leftKey)showPage(page-1);
        else if(key==KeyPress::rightKey)showPage(page+1);
        else return false;
        return true;
    }
    void mouseDown(const MouseEvent& e) override {dragger.startDraggingComponent(this,e);}
    void mouseDrag(const MouseEvent& e) override {dragger.dragComponent(this,e,&limits);}
    void paint(Graphics& g) override
    {
        g.fillAll(Colours::black);
        g.setGradientFill(ColourGradient(Colour(0xff28171c),355,0,Colour(0xff0d0b0e),355,460,true));
        g.fillRect(16,72,678,380);
        for(int inset:{4,8,12})
        {
            g.setColour(Colour(inset==8?0xffd3c5b8:0xff65595b));
            g.drawRect(getLocalBounds().reduced(inset),1);
        }
        g.drawImageAt(pillar,0,0);
        g.drawImageTransformed(pillar,AffineTransform::scale(-1.f,1.f).translated(710.f,0.f));
        g.drawImage(panel.title,232,19,246,43,0,0,316,55);
        g.drawImageAt(panel.ornament,190,454);
        auto serif=[](float size){return Font(FontOptions("Georgia",size,Font::plain));};
        g.setColour(Colour(0xffe9d5be));
        g.setFont(serif(16));
        g.drawText("M A N U A L",49,22,150,34,Justification::centredLeft);
        g.setColour(Colour(0xff9e847b));
        g.drawHorizontalLine(71,40,670);
        g.setColour(Colour(0xffff9174));
        g.fillRect(58+page*127,116,86,2);
        auto& chapter=chapters[page];
        g.setFont(serif(27));
        g.setColour(Colour(0xffffead1));
        g.drawText(chapter.title,48,127,614,37,Justification::centred);
        for(int i=0;i<3;++i)
        {
            auto& topic=chapter.topics[i];
            int y=178+i*95;
            Panel::drawJewel(g, -39,y+10-42,Colour(0xffef5849));
            g.setFont(serif(19));
            g.setColour(Colour(0xffefbc94));
            g.drawText(topic.heading,74,y,585,22,Justification::centredLeft);
            g.setFont(Font(FontOptions("Segoe UI",17.f,Font::plain)));
            g.setColour(Colour(0xffebe6e4));
            g.drawMultiLineText(topic.body,74,y+40,581,Justification::left,2.f);
        }
    }
};

