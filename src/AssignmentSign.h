#pragma once

struct AssignmentSign final : Component
{
    Panel& panel;
    Rack& rack;
    TextButton save{"Save MIDI Assign"}, load{"Load MIDI Assign"}, forget{"Forget All"};
    std::unique_ptr<FileChooser> picker;

    explicit AssignmentSign(Panel& p):panel(p),rack(p.r)
    {
        setLookAndFeel(&panel.iron);
        for(auto* b:{&save,&load,&forget})
        {
            addAndMakeVisible(*b);
            b->setColour(TextButton::textColourOffId,Colour(b==&forget?0xffffa699:0xfff4e9df));
        }
        save.setBounds(46,35,155,32);
        load.setBounds(204,35,155,32);
        forget.setBounds(362,35,111,32);
        save.onClick=[this]{choose(true);};
        load.onClick=[this]{choose(false);};
        forget.onClick=[this]
        {
            AlertWindow::showOkCancelBox(MessageBoxIconType::QuestionIcon,"Forget all MIDI assignments?",
                "Remove every macro link from all four slots? Saved files and plugin settings will stay unchanged.",
                "Forget All","Cancel",this,ModalCallbackFunction::create([self=SafePointer<AssignmentSign>(this)](int ok){
                    if(ok && self) self->clearLinks();
                }));
        };
    }
    ~AssignmentSign() override {setLookAndFeel(nullptr);}
    void changed()
    {
        panel.learn.stop();
        panel.repaint();
        rack.updateHostDisplay(AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    }
    void clearLinks()
    {
        {
            const ScopedLock lock(rack.getCallbackLock());
            for(auto& s:rack.slots)s.links.clear();
        }
        rack.status="All MIDI assignments removed";
        changed();
    }
    static String parameterKey(AudioProcessorParameter* param)
    {
        if(auto* hosted=dynamic_cast<HostedAudioProcessorParameter*>(param))
            return hosted->getParameterID();
        return param->getName(128);
    }
    bool writeLinks(const File& file)
    {
        Rack::Slot snapshot[16];
        {
            const ScopedLock lock(rack.getCallbackLock());
            std::copy_n(rack.slots,16,snapshot);
        }
        XmlElement root("PalladiumAssignments");
        root.setAttribute("version",1);
        for(int i=0;i<16;i++)
        {
            auto& s=snapshot[i];
            if(!s.plugin || s.links.empty())continue;
            auto d=s.plugin->getPluginDescription();
            for(auto l:s.links)
            {
                auto* param=s.plugin->getParameters()[l.param];
                if(!param)return false;
                auto* item=root.createNewChildElement("Link");
                item->setAttribute("slot",i);
                item->setAttribute("plugin",d.name);
                item->setAttribute("vendor",d.manufacturerName);
                item->setAttribute("id",String(d.uniqueId));
                item->setAttribute("macro",l.knob-1);
                item->setAttribute("parameter",parameterKey(param));
            }
        }
        if(root.getNumChildElements()==0){rack.status="No MIDI assignments to save";return false;}
        if(!file.replaceWithText(root.toString())){rack.status="Could not write assignment file";return false;}
        rack.status="Saved "+String(root.getNumChildElements())+" links to "+file.getFileName();
        return true;
    }
    bool readLinks(const File& file)
    {
        rack.status="Invalid assignment file. Current links kept.";
        if(file.getSize()>8*1024*1024)return false;
        auto root=XmlDocument::parse(file);
        if(!root || !root->hasTagName("PalladiumAssignments") || root->getStringAttribute("version")!="1"
           || root->getNumChildElements()==0)return false;
        Rack::Slot next[16];
        {
            const ScopedLock lock(rack.getCallbackLock());
            for(int i=0;i<16;i++)next[i].plugin=rack.slots[i].plugin;
        }
        // Resolve every stable VST3 ID before swapping any live links.
        std::map<String,int> indices[16];
        for(auto* item:root->getChildIterator())
        {
            int i=item->getIntAttribute("slot",-1), m=item->getIntAttribute("macro",-1);
            auto key=item->getStringAttribute("parameter");
            if(!item->hasTagName("Link") || !isPositiveAndBelow(i,16) || m<1 || m>8 || key.isEmpty()
               || String(i)!=item->getStringAttribute("slot") || String(m)!=item->getStringAttribute("macro"))return false;
            auto& s=next[i];
            rack.status="Check Slot "+String::charToString(65+i/4)+(i%4==0 ? String(" instrument") : " FX "+String(i%4))+". Current links kept.";
            if(!s.plugin)return false;
            auto d=s.plugin->getPluginDescription();
            if(d.name!=item->getStringAttribute("plugin") || d.manufacturerName!=item->getStringAttribute("vendor")
               || String(d.uniqueId)!=item->getStringAttribute("id"))return false;
            if(s.links.empty())
                for(auto* p:s.plugin->getParameters())
                    if(p->isAutomatable())indices[i].emplace(parameterKey(p),p->getParameterIndex());
            auto it=indices[i].find(key);
            if(it==indices[i].end())return false;
            s.links.push_back({m+1,it->second,rack.controls[m+1]->get()});
            indices[i].erase(it);
        }
        {
            const ScopedLock lock(rack.getCallbackLock());
            for(int i=0;i<16;i++)if(next[i].plugin!=rack.slots[i].plugin)return false;
            for(int i=0;i<16;i++)rack.slots[i].links.swap(next[i].links);
        }
        rack.status="Loaded "+String(root->getNumChildElements())+" links from "+file.getFileName();
        changed();
        return true;
    }
    void choose(bool writing)
    {
        auto dir=File::getSpecialLocation(File::userDocumentsDirectory);
        picker=std::make_unique<FileChooser>(writing?"Save MIDI Assign":"Load MIDI Assign",
            writing?dir.getChildFile("Palladium.pmap"):dir,"*.pmap");
        picker->launchAsync(FileBrowserComponent::canSelectFiles | (writing?
            FileBrowserComponent::saveMode|FileBrowserComponent::warnAboutOverwriting:FileBrowserComponent::openMode),
            [self=SafePointer<AssignmentSign>(this),writing](const FileChooser& f){
                auto file=f.getResult();
                if(!self || file==File{})return;
                if(writing) self->writeLinks(file.getFileExtension().isEmpty()?file.withFileExtension("pmap"):file);
                else self->readLinks(file);
            });
    }
    void paint(Graphics& g) override
    {
        auto steel=[&](float x,float y,float w,float h,float round,bool vertical)
        {
            ColourGradient metal(Colour(0xff43393a),x,y,Colour(0xff413639),
                                 vertical?x+w:x,vertical?y:y+h,false);
            metal.addColour(.09,Colour(0xffac9e97));
            metal.addColour(.23,Colour(0xfffff6e9));
            metal.addColour(.39,Colour(0xff8b7f7d));
            metal.addColour(.61,Colour(0xff3d373c));
            metal.addColour(.81,Colour(0xffc5bab3));
            metal.addColour(.92,Colour(0xff857775));
            g.setGradientFill(metal);
            g.fillRoundedRectangle(x,y,w,h,round);
        };
        // Fluted pipe and the two stepped collars under the first wall column.
        steel(23,0,10,38,2,true);
        for(float y:{0.f,21.f})
        {
            steel(17,y,22,5,2,false);
            steel(20,y+5,16,4,1,true);
            steel(19,y+9,18,3,1,false);
        }
        steel(2,26,512,50,25,false);
        g.setColour(Colour(0xff201a1c));
        g.fillRoundedRectangle(5,29,506,44,22);
        steel(6,30,504,42,21,false);
        g.setColour(Colour(0xff100d10));
        g.fillRoundedRectangle(8,32,500,38,19);
        for(int x:{28,491})
        {
            steel((float)x-16,35,32,32,16,true);
            g.setColour(Colour(0xff1b1417));
            g.fillEllipse((float)x-14,37,28,28);
            for(int i=0;i<4;i++)
            {
                auto p=Point<float>((float)x,51).getPointOnCircumference(7.f,i*MathConstants<float>::halfPi);
                g.setColour(Colour(0xffc4b8ab));
                g.drawEllipse(p.x-5,p.y-5,10,10,1.2f);
            }
            Panel::drawJewel(g,x-96,9,Colour(0xffff5142));
        }
    }
};
