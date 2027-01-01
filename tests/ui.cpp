// Drives the real editor and hosts the built Palladium VST3 inside it.
// Arguments: the .vst3 to host and a folder for the pictures.
#include "../src/Palladium.cpp"
struct Mock:AudioPluginInstance {
    int notes=0, calls=0;
    float level=0;
    void fillInPluginDescription(PluginDescription&) const override {}
    void prepareToPlay(double,int) override {}
    void releaseResources() override {}
    void processBlock(AudioBuffer<float>& b,MidiBuffer& m) override {
        ++calls;
        for(auto e:m) notes+=e.getMessage().isNoteOn()?1:-1;
        m.clear();
        if(level) for(int c=0;c<2;++c) FloatVectorOperations::fill(b.getWritePointer(c),notes*level,b.getNumSamples());
        else b.applyGain(.5f);
    }
    String title="Mock";
    const String getName() const override {return title;}
    bool acceptsMidi() const override {return true;}
    bool producesMidi() const override {return false;}
    double getTailLengthSeconds() const override {return 0;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override {return {};}
    void changeProgramName(int,const String&) override {}
    bool hasEditor() const override {return false;}
    AudioProcessorEditor* createEditor() override {return nullptr;}
    void getStateInformation(MemoryBlock&) override {}
    void setStateInformation(const void*,int) override {}
};
#ifdef _WIN32
#include <windows.h>
#undef small
// The CLAP version scales the window itself, and keeps JUCE from doing so. A LINK must still be
// dropped where the mouse is, and the knob that follows it must be as large as the real one.
static bool clapWindow()
{
    const double scale=Desktop::getInstance().getDisplays().getPrimaryDisplay()->scale;
    Rack r; Component frame, wrapper; frame.setBounds(30,50,900,560); frame.addToDesktop(ComponentPeer::windowHasTitleBar);
    std::unique_ptr<AudioProcessorEditor> ui(r.createEditor()); ui->setScaleFactor((float)scale);
    wrapper.addAndMakeVisible(*ui); ui->setTopLeftPosition(0,0); wrapper.setBounds(wrapper.getLocalArea(ui.get(),ui->getLocalBounds()));
    wrapper.addToDesktop(0,frame.getWindowHandle()); wrapper.getPeer()->setCustomPlatformScaleFactor(1.0); wrapper.getPeer()->setBounds(wrapper.getBounds(),false);
    auto& panel=static_cast<PalladiumEditor&>(*ui).panel; const auto tab=Panel::tab(5).getCentre();
    // Where Windows has it, in real pixels: the wrapper counts in those.
    const auto inside=wrapper.getLocalPoint(&panel,tab.toFloat()); POINT p{roundToInt(inside.x),roundToInt(inside.y)}; ClientToScreen((HWND)wrapper.getWindowHandle(),&p);
    const auto there=Desktop::getInstance().getDisplays().physicalToLogical(Point<float>((float)p.x,(float)p.y)), here=panel.localPointToGlobal(tab.toFloat());
    const auto knob=wrapper.getLocalArea(&panel,juce::Rectangle<float>(100,100)); const auto copy=panel.sizeOnScreen({100,100});
    printf("CLAP window at %d%%: LINK at %.0f,%.0f for the mouse and %.0f,%.0f for Palladium; a knob of %.0f and its copy of %.0f pixels\n",roundToInt(scale*100),there.x,there.y,here.x,here.y,knob.getWidth(),copy.x*scale);
    const bool ok=there.getDistanceFrom(here)<2 && std::abs(knob.getWidth()-copy.x*scale)<2.5; wrapper.removeFromDesktop(); return ok;
}
#endif
int main(int argc,char** argv){
    if(argc<3){puts("usage: palladium_ui <Palladium.vst3> <picture folder>");return 99;}
    const String vst3{CharPointer_UTF8(argv[1])};
    const auto pictures=File(String(CharPointer_UTF8(argv[2])));
    ScopedJuceInitialiser_GUI init;
    CrashGuard::folder=File::getSpecialLocation(File::tempDirectory).getChildFile("palladium-test-"+Uuid().toString());
    const ScopeGuard tidy{[]{CrashGuard::folder.deleteRecursively();}};
    Rack r;
    for(int i=0;i<16;i++){
        auto p=std::make_shared<Mock>();
        if(i%4==0)p->level=i/4+1.f;
        r.replace(i,{p,{}});
    }
    r.prepareToPlay(48000,128);
    AudioBuffer<float> audio(2,1024);
    MidiBuffer m;
    m.addEvent(MidiMessage::noteOn(1,60,1.f),0);
    for(int i=0;i<6;i++){
        if(i<4){r.controls[0]->setValueNotifyingHost(i%2);r.controls[1]->setValueNotifyingHost(i/2);}
        if(i==4){r.controls[0]->setValueNotifyingHost(.5f);r.controls[1]->setValueNotifyingHost(.5f);}
        if(i==5)m.addEvent(MidiMessage::noteOff(1,60),0);
        r.processBlock(audio,m);
        float expected=i==5?0.f:(i+1)*.125f;
        printf("%d: %f expected %f\n",i,audio.getSample(0,1023),expected);
        for(int c=0;c<2;c++)if(audio.getSample(c,1023)!=expected)return 1;
        for(auto& s:r.slots)if(static_cast<Mock*>(s.plugin.get())->calls!=(i+1)*8)return 2;
    }
    Rack empty;
    std::unique_ptr<AudioProcessorEditor> ui(empty.createEditor());
    ui->setVisible(true);
    auto& panel=static_cast<PalladiumEditor&>(*ui).panel;
    if(ui->getWidth()!=1280 || ui->getHeight()!=752)return 18;
    auto mapPoint=[](Point<int> p){return Point<float>(96.f+p.x*.85f,56.4f+p.y*.85f).roundToInt();};
    auto hit=[&](Point<int> p){return ui->getComponentAt(mapPoint(p));};
    if(ui->getComponentAt(50,376)!=ui.get() || ui->getComponentAt(1230,376)!=ui.get())return 19;
    for(int c=0;c<2;++c) if(hit(Panel::chip(c).getCentre())!=&panel || Panel::controlAt(Panel::chip(c).getCentre())!=c)return 34;
    for(int e=0;e<4;++e)
        if(hit(panel.mutes[e].getBounds().getCentre())!=&panel.mutes[e] || hit(panel.solos[e].getBounds().getCentre())!=&panel.solos[e]
           || hit(panel.faders[e].getBounds().getCentre())!=&panel.faders[e])return 35;
    for(float zoom:{.5f,1.5f,2.f,1.f})
    {
        ui->setSize(roundToInt(1280*zoom),roundToInt(752*zoom));
        auto at=[&](Point<int> p){return ui->getComponentAt((mapPoint(p).toFloat()*zoom).roundToInt());};
        if(at(panel.knobs[7].getBounds().getCentre())!=&panel.knobs[7] || at(panel.buttons[15].getBounds().getCentre())!=&panel.buttons[15])return 36;
        auto& w=static_cast<PalladiumEditor&>(*ui);
        if(w.percent!=roundToInt(zoom*100) || w.size.getButtonText()!=String(w.percent)+"%" || at({0,0})==nullptr)return 37;
        w.timerCallback();
        if(WindowSize::load()!=w.percent)return 39;
        if(zoom!=1.f){std::unique_ptr<AudioProcessorEditor> again(empty.createEditor()); if(again->getWidth()!=ui->getWidth())return 40;}
    }
    puts("Slot controls, pad links and resizing PASS");
    if(!panel.title.isValid() || !panel.ornament.isValid() || !panel.art.isValid() || !panel.cathedral.isValid()) return 5;
    for(auto& b:panel.buttons)
        if(hit(b.getBounds().getCentre())!=&b || b.getBounds().intersects(panel.pad.toNearestInt()))return 6;
    for(int k=0;k<8;k++){
        if(hit(panel.handle(k).getCentre())!=&panel)return 7;
        if(hit(panel.knobs[k].getBounds().getCentre())!=&panel.knobs[k])return 8;
    }
    for(int i=0;i<4;i++){
        auto pt=panel.pad.getRelativePoint(float(i%2),float(i/2));
        if(hit(pt.roundToInt())!=&panel)return 9;
        empty.controls[0]->setValueNotifyingHost(float(i%2));
        empty.controls[1]->setValueNotifyingHost(float(i/2));
        panel.timerCallback();
        if(!ui->createComponentSnapshot(ui->getLocalBounds()).isValid())return 10;
    }
    puts("Controls and corners PASS");
    empty.controls[0]->setValueNotifyingHost(.5f);
    empty.controls[1]->setValueNotifyingHost(.5f);
    panel.timerCallback();
    auto img=ui->createComponentSnapshot(ui->getLocalBounds());
    if(!img.isValid())return 3;
    FileOutputStream out(pictures.getChildFile("Preview.png"));
    out.setPosition(0); out.truncate();
    if(!PNGImageFormat().writeImageToStream(img,out))return 4;
    out.flush();
    {
        Rack busy; const char* names[]{"Omnisphere","TDR Nova","","","Kontakt 8"};
        for(int i=0;i<5;++i) if(names[i][0]){auto p=std::make_shared<Mock>();p->title=names[i];busy.replace(i,{p,{}});}
        Rack::Slot gone; gone.lost=std::make_shared<XmlElement>("slot"); gone.lost->setAttribute("path","C:\\VST3\\Pianoteq 9.vst3"); busy.replace(8,gone);
        busy.bypass[1]->setValueNotifyingHost(1); busy.mute[1]->setValueNotifyingHost(1); busy.solo[0]->setValueNotifyingHost(1); busy.level[0]->setValueNotifyingHost(.7f);
        busy.cc[0]=128+1; busy.cc[4]=128+74; busy.status="Slot C instrument: Pianoteq 9 was not found"; WindowSize::save(150);
        std::unique_ptr<AudioProcessorEditor> e(busy.createEditor());
        if(e->getWidth()!=1920 || e->getHeight()!=1128)return 38;
        auto shot=e->createComponentSnapshot(e->getLocalBounds());
        FileOutputStream f(pictures.getChildFile("Busy.png")); f.setPosition(0); f.truncate(); PNGImageFormat().writeImageToStream(shot,f);
        LinkEditor range(*e,busy,0,busy.slots[0].plugin,{2,0});
        auto small=range.createComponentSnapshot(range.getLocalBounds());
        FileOutputStream g(pictures.getChildFile("Range.png")); g.setPosition(0); g.truncate(); PNGImageFormat().writeImageToStream(small,g);
        e.reset(); busy.replace(0,{}); range.apply();   // harmless once its editor has gone
    }
    for(int k=0;k<8;k++)
        if(hit(panel.tab(k).getCentre())!=&panel)return 11;
    auto& host=static_cast<PalladiumEditor&>(*ui);
    if(ui->getComponentAt(host.manual.getBounds().getCentre())!=&host.manual)return 26;
    if(ui->getComponentAt(host.size.getBounds().getCentre())!=&host.size)return 41;
    host.manual.onClick();
    auto* book=host.book.get();
    if(!book || !book->isShowing() || book->page!=0)return 27;
    for(int k=0;k<5;k++){
        if(book->getComponentAt(book->tabs[k].getBounds().getCentre())!=&book->tabs[k])return 28;
        book->tabs[k].onClick();
        if(book->page!=k)return 29;
        auto picture=book->createComponentSnapshot(book->getLocalBounds());
        FileOutputStream pageFile(pictures.getChildFile("Manual"+String(k)+".png"));
        pageFile.setPosition(0);pageFile.truncate();
        if(!PNGImageFormat().writeImageToStream(picture,pageFile))return 30;
    }
    book->close.onClick();
    if(book->isVisible())return 31;
    host.manual.onClick();
    if(host.book.get()!=book || book->page!=0 || !book->isShowing())return 32;
    book->keyPressed(KeyPress(KeyPress::escapeKey));
    if(book->isVisible())return 33;
    puts("Manual open, five pages, close, reopen and Escape PASS");
    OwnedArray<PluginDescription> desc;
    empty.formats.getFormat(0)->findAllTypesForFile(desc,vst3);
    if(desc.isEmpty())return 12;
    String err;
    Rack::Plugin plug=empty.formats.createPluginInstance(*desc[0],48000,128,err);
    if(!plug)return 13;
    empty.replace(0,{plug,{}});
    empty.prepareToPlay(48000,128);
    panel.windows[0]=std::make_unique<Window>(plug,&panel);
    Timer::callAfterDelay(500,[]{MessageManager::getInstance()->stopDispatchLoop();});
    MessageManager::getInstance()->runDispatchLoop();
    auto* editor=panel.windows[0]->getContentComponent();
    printf("editor %dx%d\n",editor->getWidth(),editor->getHeight());
    for(int k=0;k<8;k++)
    {
        // The hosted Palladium opens at the size the user chose last.
        auto point=editor->localPointToGlobal((mapPoint(Point<int>(80+k*160,653)).toFloat()*((float)editor->getWidth()/1280)).roundToInt());
        panel.dropLink(point,k+2);
        printf("drop %d %s\n",k,empty.status.toRawUTF8());
        if(empty.slots[0].links.size()!=k+1 || empty.slots[0].links.back().param!=k+2)return 14;
    }
    empty.controls[2]->setValueNotifyingHost(.73f);
    empty.processBlock(audio,m);
    if(std::abs(plug->getParameters()[2]->getValue()-.73f)>.001f)return 15;
    panel.dropLink(editor->localPointToGlobal(Point<int>(editor->getWidth()/2,editor->getHeight()/30)),5);
    if(!panel.learn.target)return 16;
    panel.touch.cancel();       // the real cursor may happen to be over the window
    plug->getParameters()[3]->sendValueChangedMessageToListeners(.5f);
    Thread::sleep(LearnGesture::settleTime+20); panel.timerCallback();
    if(!panel.learn.target)return 42;       // what moves by itself right after the drop is not the user
    plug->getParameters()[3]->sendValueChangedMessageToListeners(.6f); panel.timerCallback();
    if(!panel.learn.target)return 43;
    plug->getParameters()[2]->beginChangeGesture();
    plug->getParameters()[2]->endChangeGesture();
    panel.timerCallback();
    if(panel.learn.target || empty.slots[0].links.back().knob!=5)return 17;
    puts("Direct links, macro control and fallback PASS");
    auto& sign=static_cast<PalladiumEditor&>(*ui).sign;
    for(auto* b:{&sign.save,&sign.load,&sign.forget})
        if(ui->getComponentAt(ui->getLocalPoint(b,b->getLocalBounds().getCentre()))!=b)return 20;
    auto path=pictures.getChildFile("test.pmap");
    auto wrong=path.getSiblingFile("mismatch.pmap");
    if(!sign.writeLinks(path))return 21;
    sign.clearLinks();
    if(!empty.slots[0].links.empty())return 22;
    if(!sign.readLinks(path) || empty.slots[0].links.size()!=8 || empty.slots[0].links.back().knob!=5)return 23;
    wrong.replaceWithText(path.loadFileAsString().replace("plugin=\"Palladium\"","plugin=\"Other\""));
    if(sign.readLinks(wrong) || empty.slots[0].links.size()!=8)return 24;
    if(std::abs(plug->getParameters()[2]->getValue()-.73f)>.001f)return 25;
   #ifdef _WIN32
    if(!clapWindow())return 44;
   #endif
    puts("Sign hit tests, save, clear, load, mismatched plugin and unchanged parameter PASS");
    panel.windows[0].reset();    puts("PASS");
}
