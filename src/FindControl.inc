int palladiumFindControl(juce::AudioProcessorEditor& editor,juce::Point<int> point)
{
    if(auto* vst=dynamic_cast<juce::VST3PluginWindow*>(&editor))
        return vst->palladiumAt(point);
    for(auto* c=editor.getComponentAt(point); c; c=c->getParentComponent())
    {
        if(int a=editor.getControlParameterIndex(*c);a>=0) return a;
        if(c==&editor) break;
    }
    return -1;
}
