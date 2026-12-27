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
    const String getName() const override {return "Mock";}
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
int main(){
    ScopedJuceInitialiser_GUI init;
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
    FileOutputStream out(File::getCurrentWorkingDirectory().getChildFile("Preview.png"));
    out.setPosition(0); out.truncate();
    if(!PNGImageFormat().writeImageToStream(img,out))return 4;
    out.flush();
    for(int k=0;k<8;k++)
        if(hit(panel.tab(k).getCentre())!=&panel)return 11;
    auto& host=static_cast<PalladiumEditor&>(*ui);
    if(ui->getComponentAt(host.manual.getBounds().getCentre())!=&host.manual)return 26;
    host.manual.onClick();
    auto* book=host.book.get();
    if(!book || !book->isShowing() || book->page!=0)return 27;
    for(int k=0;k<5;k++){
        if(book->getComponentAt(book->tabs[k].getBounds().getCentre())!=&book->tabs[k])return 28;
        book->tabs[k].onClick();
        if(book->page!=k)return 29;
        auto picture=book->createComponentSnapshot(book->getLocalBounds());
        FileOutputStream pageFile(File::getCurrentWorkingDirectory().getChildFile("Manual"+String(k)+".png"));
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
    empty.formats.getFormat(0)->findAllTypesForFile(desc,File::getCurrentWorkingDirectory().getChildFile("Palladium_artefacts/Release/VST3/Palladium.vst3").getFullPathName());
    if(desc.isEmpty())return 12;
    String err;
    Rack::Plugin plug=empty.formats.createPluginInstance(*desc[0],48000,128,err);
    if(!plug)return 13;
    empty.replace(0,{plug,{}});
    empty.prepareToPlay(48000,128);
    panel.windows[0]=std::make_unique<Window>(plug);
    Timer::callAfterDelay(500,[]{MessageManager::getInstance()->stopDispatchLoop();});
    MessageManager::getInstance()->runDispatchLoop();
    auto* editor=panel.windows[0]->getContentComponent();
    printf("editor %dx%d\n",editor->getWidth(),editor->getHeight());
    for(int k=0;k<8;k++)
    {
        auto point=editor->localPointToGlobal(mapPoint(Point<int>(80+k*160,653)));
        panel.dropLink(point,k);
        printf("drop %d %s\n",k,empty.status.toRawUTF8());
        if(empty.slots[0].links.size()!=k+1 || empty.slots[0].links.back().param!=k+2)return 14;
    }
    empty.controls[2]->setValueNotifyingHost(.73f);
    empty.processBlock(audio,m);
    if(std::abs(plug->getParameters()[2]->getValue()-.73f)>.001f)return 15;
    panel.dropLink(editor->localPointToGlobal(Point<int>(640,25)),3);
    if(!panel.learn.target)return 16;
    plug->getParameters()[2]->beginChangeGesture();
    plug->getParameters()[2]->endChangeGesture();
    panel.timerCallback();
    if(panel.learn.target || empty.slots[0].links.back().knob!=5)return 17;
    puts("Direct links, macro control and fallback PASS");
    auto& sign=static_cast<PalladiumEditor&>(*ui).sign;
    for(auto* b:{&sign.save,&sign.load,&sign.forget})
        if(ui->getComponentAt(ui->getLocalPoint(b,b->getLocalBounds().getCentre()))!=b)return 20;
    auto path=File::getCurrentWorkingDirectory().getChildFile("test.pmap");
    auto wrong=path.getSiblingFile("mismatch.pmap");
    if(!sign.writeLinks(path))return 21;
    sign.clearLinks();
    if(!empty.slots[0].links.empty())return 22;
    if(!sign.readLinks(path) || empty.slots[0].links.size()!=8 || empty.slots[0].links.back().knob!=5)return 23;
    wrong.replaceWithText(path.loadFileAsString().replace("plugin=\"Palladium\"","plugin=\"Other\""));
    if(sign.readLinks(wrong) || empty.slots[0].links.size()!=8)return 24;
    if(std::abs(plug->getParameters()[2]->getValue()-.73f)>.001f)return 25;
    puts("Sign hit tests, save, clear, load, mismatched plugin and unchanged parameter PASS");
    panel.windows[0].reset();    puts("PASS");
}










