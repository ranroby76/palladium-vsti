#pragma once
#ifdef _MSC_VER
#include <excpt.h>
#endif
#ifndef _WIN32
#include <fcntl.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <unistd.h>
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

// A file in memory that one rack keeps to itself. Nobody else can open it while the rack lives.
#ifdef _WIN32
struct GuardPage
{
    GuardPage(const File& f,bool write,size_t):map(f,write?MemoryMappedFile::readWrite:MemoryMappedFile::readOnly,true) {}
    void* data() const {return map.getData();}
    size_t size() const {return map.getSize();}
private:
    MemoryMappedFile map;
};
#else
// JUCE maps exclusive files privately here: they are not locked, and changes never reach the disk.
struct GuardPage
{
    GuardPage(const File& f,bool write,size_t wanted)
    {
        handle=::open(f.getFullPathName().toRawUTF8(),(write?O_RDWR:O_RDONLY)|O_CLOEXEC);
        if(handle<0 || ::flock(handle,LOCK_EX|LOCK_NB)!=0 || f.getSize()<(int64)wanted) return;
        void* m=::mmap(nullptr,wanted,write?PROT_READ|PROT_WRITE:PROT_READ,MAP_SHARED,handle,0);
        if(m!=MAP_FAILED){address=m;length=wanted;}
    }
    ~GuardPage()
    {
        if(address) ::munmap(address,length);
        if(handle>=0) ::close(handle);      // also unlocks it
    }
    void* data() const {return address;}
    size_t size() const {return length;}
private:
    int handle=-1;
    void* address=nullptr;
    size_t length=0;
    JUCE_DECLARE_NON_COPYABLE(GuardPage)
};
#endif

// Remembers which hosted plugin was running if the whole process dies.
// Each rack keeps a small memory-mapped page. Storing an index there costs no system call,
// and the system writes the page to disk even when the process crashes. A page that can be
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
    std::unique_ptr<GuardPage> map;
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
                GuardPage old(f,false,sizeof(Page));
                if(old.data()==nullptr || old.size()<sizeof(Page))continue;
                auto* p=static_cast<const Page*>(old.data());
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
       #ifdef _WIN32
        const auto fresh=file;
       #else
        const auto fresh=file.withFileExtension("new");     // gets its real name once it is locked
       #endif
        {
            FileOutputStream out(fresh);
            if(!out.openedOk() || !out.writeRepeatedByte(0,sizeof(Page)))return;
        }
        map=std::make_unique<GuardPage>(fresh,true,sizeof(Page));
        if(map->data()!=nullptr && map->size()>=sizeof(Page) && (fresh==file || fresh.moveFileTo(file)))
            page=static_cast<Page*>(map->data());
        else {map.reset();fresh.deleteFile();}
    }
};
