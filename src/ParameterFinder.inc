    int palladiumAt(Point<int> point)
    {
        Vst::IParameterFinder* finder=nullptr;
        if(view->queryInterface(Vst::IParameterFinder::iid, (void**)&finder)!=kResultOk || !finder)
            return -1;
        auto rect=componentToVST3Rect({0,0,point.x,point.y});
        Vst::ParamID tag{};
        auto result=finder->findParameter(rect.right,rect.bottom,tag);
        // Some editors use logical units even when the VST3 view is in physical pixels.
        if(result!=kResultOk && (rect.right!=point.x || rect.bottom!=point.y))
            result=finder->findParameter(point.x,point.y,tag);
        finder->release();
        if(result==kResultOk)
            for(auto* param:processor.getParameters())
                if(auto* hosted=dynamic_cast<HostedAudioProcessorParameter*>(param))
                    if(hosted->getParameterID()==String(tag)) return param->getParameterIndex();
        return -1;
    }

