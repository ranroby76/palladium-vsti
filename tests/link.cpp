// Drags LINK onto the controls of a hosted plugin with real mouse input.
// Arguments: the fixture's .vst3 and a folder for the pictures. On Windows this uses the real mouse.
#include "../src/Palladium.cpp"
void pumpEvents(int ms);
void testMouse(int x,int y,int button);
bool testMouseInUse();
static int failures=0;
static void check(bool ok,const String& what){printf("  %s  %s\n",ok?"ok  ":"FAIL",what.toRawUTF8());fflush(stdout);failures+=!ok;}
static Point<int> native(Point<int> p)
{
   #if JUCE_MAC
    return p;
   #else
    return Desktop::getInstance().getDisplays().logicalToPhysical(p);
   #endif
}
static void mouse(Point<int> p,int button){const auto n=native(p);testMouse(n.x,n.y,button);pumpEvents(30);}
int main(int argc,char** argv)
{
    if(argc<3){puts("usage: palladium_link <Palladium Fixture.vst3> <picture folder>");return 99;}
    setvbuf(stdout,nullptr,_IONBF,0);
    if(argc<4 && testMouseInUse()){puts("SKIPPED: somebody is using the mouse. Add \"go\" to run anyway");return 77;}
    {
    ScopedJuceInitialiser_GUI init;
    CrashGuard::folder=File::getSpecialLocation(File::tempDirectory).getChildFile("palladium-test-"+Uuid().toString());
    Rack r; r.prepareToPlay(48000,512); WindowSize::save(50);
    if(!r.load(0,String(CharPointer_UTF8(argv[1])))){puts(r.status.toRawUTF8());return 1;}
    auto p=r.slots[0].plugin;
    DocumentWindow host("Host",Colours::black,0,false);
    std::unique_ptr<AudioProcessorEditor> ui(r.createEditor());
    host.setContentNonOwned(ui.get(),true); host.addToDesktop(); host.setTopLeftPosition(20,60); host.setVisible(true); pumpEvents(500);
    auto& panel=static_cast<PalladiumEditor&>(*ui).panel;
    panel.windows[0]=std::make_unique<Window>(p,&panel);
    auto& window=*panel.windows[0]; window.setTopLeftPosition(700,120); pumpEvents(1000);
    auto* editor=window.getContentComponent();
    check(window.isShowing() && editor->getWidth()==300,"the plugin's editor opens, "+String(editor->getWidth())+" x "+String(editor->getHeight()));
    const Point<int> places[]{{60,80},{167,80}};
    for(int k=0;k<2;++k)
    {
        const auto from=panel.localPointToGlobal(Panel::tab(k).getCentre()), to=editor->localPointToGlobal(places[k]);
        const float before=p->getParameters()[k]->getValue();
        mouse(from,0); mouse(from,1);
        check(panel.drag==k+2,"LINK "+String(k+1)+" is picked up");
        for(int i=1;i<=6;++i) mouse(from+(to-from)*i/6,0);
        check(panel.ghost && panel.ghost->isShowing() && panel.ghost->getBounds().contains(to),"a copy of the knob follows the mouse");
        mouse(to,-1);
        printf("    %s\n",r.status.toRawUTF8());
        for(int i=0;i<60 && (i<5 || panel.touch.isBusy() || panel.learn.target);++i) pumpEvents(50);
        printf("    %s\n",r.status.toRawUTF8());
        const auto links=r.linksOf(0);
        check((int)links.size()==k+1 && links.back().param==k && links.back().knob==k+2,"dropping it links "+p->getParameters()[k]->getName(20));
        check(std::abs(p->getParameters()[k]->getValue()-before)<.002f,"the control returns to its place: "+String(before)+", "+String(p->getParameters()[k]->getValue()));
        check(window.isShowing(),"the plugin's window stays open");
        r.controls[k+2]->setValueNotifyingHost(.9f); AudioBuffer<float> b(2,512); MidiBuffer m; for(int i=0;i<20;++i) r.processBlock(b,m);
        check(std::abs(p->getParameters()[k]->getValue()-.9f)<.01f,"the macro moves it");
        panel.learn.stop();
    }
    FileOutputStream f(File(String(CharPointer_UTF8(argv[2]))).getChildFile("Editor.png")); f.setPosition(0); f.truncate();
    PNGImageFormat().writeImageToStream(ui->createComponentSnapshot(ui->getLocalBounds(),true,2.f),f);
    panel.windows[0].reset(); host.clearContentComponent(); ui.reset(); p.reset();
    }
    CrashGuard::folder.deleteRecursively();
    puts(failures?"FAILED":"PASSED"); fflush(stdout); return failures;
}
