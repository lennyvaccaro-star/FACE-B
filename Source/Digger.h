#pragma once
// Finds freely licensed records on the Internet Archive and brings them home.
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include "Engine/Analysis.h"
#include <set>

struct RecordInfo
{
    juce::String id, title, artist, year, licenceUrl, pageUrl, fileUrl, localPath, coverUrl, direct; // direct: the server that holds the file, valid for a while
    double excerptStart = -1;
    juce::int64 clipFrom = 0, clipSize = 0, fileSize = 0; double seconds = 0; int downloads = 0;   // only this part of the MP3 is downloaded (0 = all of it)
    std::array<faceb::Chop, faceb::numPads> chops;
    bool hasChops = false;

    bool isLocal() const { return id.isEmpty(); }
    juce::String key() const { return isLocal() ? localPath : fileUrl; }
    juce::String licenceName() const;
    juce::String licenceAdvice() const;   // what the licence asks, in a few words
    juce::String credit() const;
    juce::ValueTree toTree() const;
    static RecordInfo fromTree (const juce::ValueTree&);
};

struct DigFilter
{
    int region = 0, style = 1, fame = 0, licence = 0, yearFrom = 0, yearTo = 0;
    bool operator== (const DigFilter& o) const { return region == o.region && style == o.style && fame == o.fame && licence == o.licence && yearFrom == o.yearFrom && yearTo == o.yearTo; }
    static const juce::StringArray& regions();
    static const juce::StringArray& styles();
    static const juce::StringArray& fames();
    static const juce::StringArray& licences();
    static const juce::StringArray& eras();
    static void eraRange (int index, int& from, int& to);
    int eraIndex() const;
    juce::String query (int relax) const; // relax 0..3 : drops fame, years, then region
};

class Digger
{
public:
    using Stop = std::function<bool()>;
    // finds one random playable record ; empty error = ok ; may be called from several threads
    juce::String findNext (const DigFilter&, RecordInfo& out, bool& widened, const Stop&);
    // the catalogue shipped with the plugin: records already heard once, with their tempo
    struct Entry { RecordInfo info; double bpm = 0; int styles = 0, regions = 0; };
    static juce::var toJson (const Entry&); void loadCatalogue (const juce::File&); int catalogueSize() const { return (int) catalogue.size(); }
    bool fromCatalogue (const DigFilter&, double bpm, RecordInfo& out, std::mt19937&);
    static void chooseClip (RecordInfo&, std::mt19937&);
    juce::String fetchPart (const RecordInfo&, juce::int64 offset, juce::int64 size, juce::MemoryBlock&, const Stop&); // of the clip
    static juce::File clipFile (const RecordInfo&); static bool storeClip (const RecordInfo&, const juce::MemoryBlock&);
    juce::String fetch (const RecordInfo&, juce::File& out, const Stop&);

    static juce::File coverFile (const RecordInfo&);            // where the sleeve lives on disk (may not exist)
    static void saveEmbeddedCover (const juce::File& audio, const RecordInfo&);
    bool fetchCover (const RecordInfo&, const Stop&);           // the record's own sleeve
    static bool licenceAllowed (const juce::String& url, int mode);
    static juce::File cacheFolder();
    static juce::File dataFolder();
    static bool pickTrack (const juce::var& metadata, RecordInfo& out, std::mt19937& rng, std::vector<RecordInfo>* siblings = nullptr);
    static void parseSearch (const juce::var& json, int licenceMode, std::vector<RecordInfo>& out, int& numFound);
    int lastFound = 0;
private:
    static bool get (const juce::URL&, juce::MemoryBlock&, const Stop&, juce::int64 maxBytes, juce::String& error, const juce::String& range = {});
    juce::String refill (const DigFilter&, const Stop&); static juce::File poolFile (const juce::String& query);
    juce::CriticalSection poolLock; std::vector<RecordInfo> pool; DigFilter poolFilter; int poolRelax = 0; bool poolValid = false;
    std::set<juce::String> seen, heard; std::vector<Entry> catalogue; bool heardLoaded = false;
    std::mt19937 rng { std::random_device{}() };
};

// decodes any audio file to 44.1 kHz stereo
bool decodeAudio (const juce::File&, faceb::Stereo& out, double maxSeconds, juce::String& error);
bool decodeMp3Memory (const juce::MemoryBlock&, faceb::Stereo& out);
