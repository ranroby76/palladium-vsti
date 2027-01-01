#pragma once
#ifdef _MSC_VER
#include <excpt.h>
#endif

// Runs one block of a hosted plugin. Returns false if the plugin crashed in it.
// A crash that escaped from here would skip every unlock on its way to the host. The host then
// waits for our callback lock for ever, so the DAW freezes instead of reporting the crash.
// The caller must never use a crashed plugin again: it may hold its own locks as well.
inline bool runsCleanly(AudioPluginInstance& plugin,AudioBuffer<float>& audio,MidiBuffer& midi)
{
   #ifdef _MSC_VER
    __try {plugin.processBlock(audio,midi);}
    __except(_exception_code()==0xc00000fd /* stack overflow */ || _exception_code()==0x80000003 /* breakpoint */
             ? EXCEPTION_CONTINUE_SEARCH : EXCEPTION_EXECUTE_HANDLER) {return false;}
   #else
    try {plugin.processBlock(audio,midi);} catch(...) {return false;}
   #endif
    return true;
}

// Remembers which hosted plugin was running if the whole process dies.
// Each rack keeps a small memory-mapped page. Storing an index there costs no system call,
// and Windows writes the page to disk even when the process crashes. A page that can be
// opened again was left behind by a dead process, so the plugin it names goes on a block
// list and is skipped the next time a project is restored.
struct CrashGuard
{
    struct Page
    {
        std::atomic<int> loading, running;   // slot index + 1, or 0
        char path[16][1024];
    };
    static_assert(std::atomic<int>::is_always_lock_free);

    // Tests point this somewhere else.
    inline static File folder=File::getSpecialLocation(File::userApplicationDataDirectory)
        .getChildFile("Fanan").getChildFile("Palladium");
    static File blockList(){return folder.getChildFile("blocked.txt");}

    ~CrashGuard()
    {
        page=nullptr;
        if(map){map.reset();file.deleteFile();}
    }
    static bool isBlocked(const String& path)
    {
        collect();
        return readList().contains(path,true);
    }
    static void unblock(const String& path)
    {
        collect();
        auto list=readList();
        const int before=list.size();
        list.removeString(path,true);
        if(list.size()!=before) blockList().replaceWithText(list.joinIntoString("\n"));
    }
    // Message thread. Names the plugin that is about to be scanned, created or prepared.
    void beginLoading(int slot,const String& path)
    {
        open();
        if(!page)return;
        path.copyToUTF8(page->path[slot],sizeof(page->path[slot]));
        page->loading.store(slot+1);
    }
    void endLoading(){if(page)page->loading.store(0);}
    // Watch the first seconds of audio too: some plugins load well and die on their first blocks.
    void startTrial(int slot,int samples){trial[slot].store(page?samples:0);}

    // Audio thread.
    bool enter(int slot,int samples) noexcept
    {
        const int left=trial[slot].load(std::memory_order_relaxed);
        if(left<=0)return false;
        trial[slot].store(left-samples,std::memory_order_relaxed);
        page->running.store(slot+1);
        return true;
    }
    void leave() noexcept {page->running.store(0);}

private:
    File file;
    std::unique_ptr<MemoryMappedFile> map;
    Page* page=nullptr;
    std::atomic<int> trial[16]{};

    static StringArray readList()
    {
        StringArray list;
        if(blockList().existsAsFile())list.addLines(blockList().loadFileAsString());
        list.removeEmptyStrings();
        return list;
    }
    static void collect()
    {
        for(auto& f:folder.findChildFiles(File::findFiles,false,"*.guard"))
        {
            StringArray found;
            {
                // A living rack holds its page exclusively, so this only opens abandoned ones.
                MemoryMappedFile old(f,MemoryMappedFile::readOnly,true);
                if(old.getData()==nullptr || old.getSize()<sizeof(Page))continue;
                auto* p=static_cast<const Page*>(old.getData());
                for(int slot:{p->loading.load(),p->running.load()})
                    if(isPositiveAndBelow(slot-1,16))
                        found.addIfNotAlreadyThere(String::fromUTF8(p->path[slot-1]));
            }
            f.deleteFile();
            found.removeEmptyStrings();
            if(found.isEmpty())continue;
            auto list=readList();
            for(auto& s:found)list.addIfNotAlreadyThere(s,true);
            blockList().replaceWithText(list.joinIntoString("\n"));
        }
    }
    void open()
    {
        if(page)return;
        if(!folder.createDirectory())return;
        file=folder.getChildFile(Uuid().toString()+".guard");
        {
            FileOutputStream out(file);
            if(!out.openedOk() || !out.writeRepeatedByte(0,sizeof(Page)))return;
        }
        map=std::make_unique<MemoryMappedFile>(file,MemoryMappedFile::readWrite,true);
        if(map->getData()!=nullptr && map->getSize()>=sizeof(Page)) page=static_cast<Page*>(map->getData());
        else {map.reset();file.deleteFile();}
    }
};
