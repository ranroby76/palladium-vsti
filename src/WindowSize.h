#pragma once
#include "CrashGuard.h"

// The editor size, in percent, shared by every Palladium window and project.
// 50% is the smallest size and 100% the default.
struct WindowSize
{
    static constexpr int smallest=50, standard=100, largest=200;
    static File file(){return CrashGuard::folder.getChildFile("Window size.xml");}
    static int load()
    {
        const auto xml=parseXML(file());
        return xml && xml->hasTagName("WindowSize")?jlimit(smallest,largest,xml->getIntAttribute("percent",standard)):standard;
    }
    static bool save(int percent)
    {
        XmlElement xml("WindowSize");
        xml.setAttribute("percent",percent);
        return CrashGuard::folder.createDirectory() && xml.writeTo(file());
    }
};
