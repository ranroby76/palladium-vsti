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

// Deletes a hosted plugin. The last one of a module also ends the module: first its own exit
// routine runs, as every plugin expects, and then it is unloaded if that is safe.
void* palladiumHoldModule(const wchar_t* path);
void palladiumLetGo(void* module);
void palladiumDelete(juce::AudioPluginInstance* plugin)
{
    juce::RefCountedDllHandle::Ptr module;
    if(plugin!=nullptr && plugin->getVST3Client()!=nullptr)
        module=juce::RefCountedDllHandle::getHandle(plugin->getPluginDescription().fileOrIdentifier);
    delete plugin;
    if(module==nullptr || module->getReferenceCount()>1) return;
    auto* held=palladiumHoldModule(module->getFile().getFullPathName().toWideCharPointer());
    module=nullptr;     // calls the exit routine
    palladiumLetGo(held);
}
