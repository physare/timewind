#pragma once
// Tells people when a newer Timewind is out. Every push to main publishes a "latest" GitHub release
// with a small latest.json next to the zip; this reads it in the background (at most every few hours)
// and the toolbar shows UPDATE when that build isn't the one running. Nothing installs by itself:
// clicking UPDATE opens the download page.
//
// Quiet when:
//  * this is a build made on someone's own computer (TIMEWIND_BUILD is "dev"),
//  * the PC's own updater is installed (tools/windows/install-timewind.ps1), which installs new builds itself,
//  * the person turned it off (MORE > Check for updates), skipped this version, or said "later" in the last day.
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <atomic>

#ifndef TIMEWIND_BUILD
 #define TIMEWIND_BUILD "dev"   // CI sets this to the commit it built (see CMakeLists.txt)
#endif
#ifndef TIMEWIND_VERSION
 #define TIMEWIND_VERSION "0.0.0"   // CMakeLists.txt sets this from project(... VERSION)
#endif

namespace tw
{
class UpdateCheck : private juce::Thread
{
public:
    static constexpr const char* feedUrl = "https://github.com/physare/timewind/releases/download/latest/latest.json";
    static constexpr const char* pageUrl = "https://physare.com/timewind/#download";
    static constexpr juce::int64 checkEveryMs = 6 * 60 * 60 * 1000;   // six hours
    static constexpr juce::int64 laterMs = 24 * 60 * 60 * 1000;        // "Remind me later": a day

    struct Info { juce::String version, build, notes; };

    UpdateCheck() : juce::Thread ("Timewind update check") {}
    ~UpdateCheck() override
    {
        signalThreadShouldExit();
        { const juce::ScopedLock sl (streamLock); if (stream != nullptr) stream->cancel(); }
        stopThread (8000);
    }

    static juce::String thisBuild() { return TIMEWIND_BUILD; }
    static bool isReleaseBuild() { return thisBuild() != "dev" && thisBuild().isNotEmpty(); }

    // The PC's own updater (a scheduled task) keeps this copy up to date already.
    static bool updatesItself()
    {
       #if JUCE_WINDOWS
        return juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Timewind").getChildFile ("update-timewind.ps1").existsAsFile();
       #else
        return false;
       #endif
    }

    // Shared by every Timewind open on this computer, beside the window settings.
    void setSettingsFile (const juce::File& f) { const juce::ScopedLock sl (fileLock); file = f; }

    bool enabled() { return props()->getBoolValue ("check", true); }
    void setEnabled (bool on)
    {
        { const juce::ScopedLock sl (fileLock); auto p = props(); p->setValue ("check", on); p->saveIfNeeded(); }
        changed();
        if (on) checkSoon (true);
    }

    // Called when a window opens, and now and then while it's open.
    void checkSoon (bool force = false)
    {
        if (! isReleaseBuild() || updatesItself() || ! enabled() || isThreadRunning()) return;
        const auto last = props()->getValue ("checkedAt").getLargeIntValue();
        if (force || juce::Time::currentTimeMillis() - last > checkEveryMs) startThread (juce::Thread::Priority::low);
    }

    // The newer build, if there is one worth showing now.
    bool available (Info* out = nullptr)
    {
        if (! isReleaseBuild() || updatesItself()) return false;
        auto p = props();
        if (! p->getBoolValue ("check", true)) return false;
        Info i { p->getValue ("version"), p->getValue ("build"), p->getValue ("notes") };
        if (i.build.isEmpty() || i.build == thisBuild() || i.build == p->getValue ("skipped")) return false;
        if (compareVersions (i.version, TIMEWIND_VERSION) < 0) return false;   // never offer an older one
        if (juce::Time::currentTimeMillis() < p->getValue ("laterUntil").getLargeIntValue()) return false;
        if (out != nullptr) *out = i;
        return true;
    }

    void skipThisOne()
    {
        { const juce::ScopedLock sl (fileLock); auto p = props(); p->setValue ("skipped", p->getValue ("build")); p->saveIfNeeded(); }
        changed();
    }
    void remindLater()
    {
        { const juce::ScopedLock sl (fileLock); auto p = props(); p->setValue ("laterUntil", juce::Time::currentTimeMillis() + laterMs); p->saveIfNeeded(); }
        changed();
    }

    // Goes up whenever what available() says may have changed; the toolbar polls it.
    int generation() const { return gen.load(); }

    // "0.10.0" < "0.10.1" < "0.11.0"; missing parts count as 0.
    static int compareVersions (const juce::String& a, const juce::String& b)
    {
        juce::StringArray x, y;
        x.addTokens (a.trim(), ".", {});
        y.addTokens (b.trim(), ".", {});
        for (int k = 0; k < juce::jmax (x.size(), y.size()); ++k)
        {
            const int u = x[k].getIntValue(), v = y[k].getIntValue();
            if (u != v) return u < v ? -1 : 1;
        }
        return 0;
    }

    // Reads latest.json text (the test tool calls this too).
    static bool parse (const juce::String& text, Info& out)
    {
        auto t = text.trim();
        if (t.startsWithChar ((juce::juce_wchar) 0xfeff)) t = t.substring (1);
        const auto v = juce::JSON::parse (t);
        if (! v.isObject()) return false;
        out = { v["version"].toString().trim(), v["build"].toString().trim(), v["notes"].toString().trim() };
        return out.build.isNotEmpty() && out.version.containsOnly ("0123456789.") && out.version.isNotEmpty();
    }

private:
    juce::CriticalSection fileLock, streamLock;
    juce::File file;
    std::unique_ptr<juce::WebInputStream> stream;
    std::atomic<int> gen { 0 };

    void changed() { ++gen; }

    std::unique_ptr<juce::PropertiesFile> props()
    {
        const juce::ScopedLock sl (fileLock);
        juce::PropertiesFile::Options o;
        o.millisecondsBeforeSaving = -1;
        return std::make_unique<juce::PropertiesFile> (file, o);
    }

    void run() override
    {
        juce::String text;
        {
            auto s = std::make_unique<juce::WebInputStream> (juce::URL (feedUrl), false);
            s->withConnectionTimeout (8000).withNumRedirectsToFollow (8)
              .withExtraHeaders ("User-Agent: Timewind/" TIMEWIND_VERSION "\r\nCache-Control: no-cache");
            { const juce::ScopedLock sl (streamLock); stream = std::move (s); }
            if (threadShouldExit()) return;
            if (stream->connect (nullptr) && stream->getStatusCode() == 200 && ! threadShouldExit())
                text = stream->readString();
            const juce::ScopedLock sl (streamLock);
            stream.reset();
        }
        if (threadShouldExit()) return;

        const juce::ScopedLock sl (fileLock);
        auto p = props();
        p->setValue ("checkedAt", juce::Time::currentTimeMillis());   // offline counts too: try again in a few hours
        Info i;
        if (parse (text, i))
        {
            p->setValue ("version", i.version);
            p->setValue ("build", i.build);
            p->setValue ("notes", i.notes.substring (0, 200));
        }
        p->saveIfNeeded();
        changed();
    }

    JUCE_DECLARE_NON_COPYABLE (UpdateCheck)
};
} // namespace tw
