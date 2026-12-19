#include "Digger.h"
#include <juce_graphics/juce_graphics.h>
using namespace juce;

String RecordInfo::licenceName() const
{
    const auto u = licenceUrl.toLowerCase();
    if (isLocal()) return "your file";
    if (u.contains ("publicdomain/zero") || u.contains ("/zero/")) return "CC0";
    if (u.contains ("publicdomain") || u.contains ("/mark/")) return "Public domain";
    auto part = u.fromFirstOccurrenceOf ("/licenses/", false, false);
    auto kind = part.upToFirstOccurrenceOf ("/", false, false).toUpperCase();
    auto ver = part.fromFirstOccurrenceOf ("/", false, false).upToFirstOccurrenceOf ("/", false, false);
    return kind.isEmpty() ? "see page" : ("CC " + kind + " " + ver).trim();
}
String RecordInfo::licenceAdvice() const
{
    if (isLocal()) return "clear it yourself";
    const auto n = licenceName();
    if (n.contains ("ND")) return "no remixing";
    if (n.contains ("NC")) return "not for sale";
    if (n.contains ("SA")) return "credit, same licence";
    if (n.startsWith ("CC BY")) return "credit needed";
    if (n == "CC0" || n == "Public domain") return "free to use";
    return "check the page";
}
String RecordInfo::credit() const
{
    String s; s << "\"" << title << "\" by " << (artist.isEmpty() ? String ("unknown artist") : artist);
    if (year.isNotEmpty()) s << " (" << year << ")";
    s << newLine;
    if (isLocal()) s << "Source: personal file, " << File (localPath).getFileName() << newLine << "Licence: to be cleared by you" << newLine;
    else s << "Source: " << pageUrl << newLine << "Licence: " << licenceName() << " (" << licenceUrl << ")" << newLine << "Changes: sampled, chopped and time-stretched" << newLine;
    return s;
}
ValueTree RecordInfo::toTree() const
{
    ValueTree t ("RECORD");
    t.setProperty ("id", id, nullptr).setProperty ("title", title, nullptr).setProperty ("artist", artist, nullptr).setProperty ("year", year, nullptr)
     .setProperty ("licence", licenceUrl, nullptr).setProperty ("page", pageUrl, nullptr).setProperty ("file", fileUrl, nullptr).setProperty ("path", localPath, nullptr).setProperty ("cover", coverUrl, nullptr).setProperty ("start", excerptStart, nullptr).setProperty ("cf", clipFrom, nullptr).setProperty ("cs", clipSize, nullptr);
    if (hasChops) for (auto& c : chops)
    {
        ValueTree k ("CHOP"); k.setProperty ("b", c.startBeat, nullptr).setProperty ("o", c.startOffset, nullptr).setProperty ("l", c.beats, nullptr).setProperty ("k", c.kind, nullptr).setProperty ("v", c.vox, nullptr).setProperty ("r", c.reverse, nullptr);
        t.appendChild (k, nullptr);
    }
    return t;
}
RecordInfo RecordInfo::fromTree (const ValueTree& t)
{
    RecordInfo r; r.id = t["id"].toString(); r.title = t["title"].toString(); r.artist = t["artist"].toString(); r.year = t["year"].toString();
    r.licenceUrl = t["licence"].toString(); r.pageUrl = t["page"].toString(); r.fileUrl = t["file"].toString(); r.localPath = t["path"].toString(); r.coverUrl = t["cover"].toString(); r.excerptStart = t.getProperty ("start", -1.0); r.clipFrom = (int64) t.getProperty ("cf", 0); r.clipSize = (int64) t.getProperty ("cs", 0);
    if (t.getNumChildren() == faceb::numPads)
    {
        r.hasChops = true;
        for (int i = 0; i < faceb::numPads; ++i) { auto k = t.getChild (i); auto& c = r.chops[(size_t) i]; c.startBeat = k["b"]; c.startOffset = k["o"]; c.beats = k["l"]; c.kind = k["k"]; c.vox = k["v"]; c.reverse = k["r"]; }
    }
    return r;
}

//==============================================================================
struct Term { const char* label; const char* query; };
static const Term regionTerms[] = {
    { "Anywhere", "" }, { "France", "France OR French OR francais OR Paris" }, { "USA", "USA OR American OR \"New York\" OR Chicago OR Detroit" }, { "UK", "UK OR British OR England OR London" },
    { "Brazil", "Brazil OR Brasil OR brazilian OR \"bossa nova\" OR samba" }, { "Italy", "Italy OR Italia OR italian" }, { "Spain & Latin", "Spain OR Mexico OR Argentina OR latin OR Cuba OR Colombia" },
    { "West Africa", "Nigeria OR Ghana OR Mali OR Senegal OR afrobeat OR highlife" }, { "North Africa", "Algeria OR Morocco OR Tunisia OR Egypt OR arabic OR rai" }, { "Japan", "Japan OR Japanese OR Tokyo" },
    { "India", "India OR Indian OR raga OR hindustani" }, { "Eastern Europe", "Russia OR Poland OR Ukraine OR Bulgaria OR balkan OR Romania" }, { "Germany", "Germany OR German OR Berlin" }, { "Caribbean", "Jamaica OR Haiti OR reggae OR calypso OR Trinidad" } };
static const Term styleTerms[] = {
    { "Any style", "music OR soul OR jazz OR funk OR folk OR ambient OR instrumental OR blues OR world" }, { "Soul", "soul OR \"neo soul\" OR \"neo-soul\" OR rnb OR \"r&b\" OR motown" }, { "Funk", "funk OR disco OR groove" }, { "Jazz", "jazz OR \"smooth jazz\" OR bebop OR swing" },
    { "Afro", "afrobeat OR african OR highlife OR afro" }, { "Gospel", "gospel OR choir OR spiritual" }, { "Blues", "blues" }, { "Brazil", "bossa OR samba OR mpb OR brazilian" }, { "Reggae & dub", "reggae OR dub OR ska" },
    { "Hip-hop", "\"hip hop\" OR hiphop OR \"hip-hop\" OR \"trip hop\" OR instrumental" }, { "Ambient", "ambient OR downtempo OR chillout" }, { "Psych & rock", "psychedelic OR \"progressive rock\" OR psych OR rock" }, { "Folk", "folk OR acoustic OR singer-songwriter" },
    { "Classical", "classical OR piano OR orchestra OR strings" }, { "Soundtrack", "soundtrack OR cinematic OR library" }, { "Electronic", "electronic OR synth OR electronica" } };

template <size_t N> static StringArray labels (const Term (&t)[N]) { StringArray a; for (auto& x : t) a.add (x.label); return a; }
const StringArray& DigFilter::regions()  { static const auto a = labels (regionTerms); return a; }
const StringArray& DigFilter::styles()   { static const auto a = labels (styleTerms); return a; }
const StringArray& DigFilter::fames()    { static const StringArray a { "Hits & obscure", "Obscure", "Well known" }; return a; }
const StringArray& DigFilter::licences() { static const StringArray a { "OK to sell", "OK to remix", "Every free licence" }; return a; }
const StringArray& DigFilter::eras()     { static const StringArray a { "Any year", "Before 2005", "2005 to 2009", "2010 to 2014", "2015 to 2019", "2020s" }; return a; }
void DigFilter::eraRange (int i, int& a, int& b) { static const int r[][2] = { { 0, 0 }, { 1900, 2004 }, { 2005, 2009 }, { 2010, 2014 }, { 2015, 2019 }, { 2020, 2029 } }; i = jlimit (0, 5, i); a = r[i][0]; b = r[i][1]; }
int DigFilter::eraIndex() const { for (int i = 0; i < 6; ++i) { int a, b; eraRange (i, a, b); if (a == yearFrom && b == yearTo) return i; } return 0; }

String DigFilter::query (int relax) const
{
    // only catalogues where artists and netlabels publish their own music: elsewhere anybody can
    // tag a famous record "public domain", and that would be a trap for whoever samples it
    String q ("mediatype:audio AND (collection:netlabels OR collection:jamendo-albums OR identifier:jamendo-*) AND licenseurl:*creativecommons*");
    q << " AND subject:(" << styleTerms[jlimit (0, (int) std::size (styleTerms) - 1, style)].query << ")";
    q << " AND NOT collection:(librivoxaudio OR audio_bookspoetry OR audio_podcast OR podcasts OR audio_news OR audio_religion OR radio OR oldtimeradio OR radio-aporee-maps)";
    q << " AND NOT subject:(podcast OR audiobook OR interview OR lecture OR sermon OR speech OR \"field recording\")";
    if (relax < 3 && region > 0) q << " AND (" << regionTerms[jlimit (0, (int) std::size (regionTerms) - 1, region)].query << ")";
    if (relax < 2 && yearFrom > 0) q << " AND date:[" << yearFrom << "-01-01 TO " << yearTo << "-12-31]";
    if (relax < 1 && fame == 1) q << " AND downloads:[0 TO 1500]";
    if (relax < 1 && fame == 2) q << " AND downloads:[10000 TO 999999999]";
    return q;
}

bool Digger::licenceAllowed (const String& url, int mode)
{
    const auto u = url.toLowerCase();
    if (! (u.contains ("creativecommons.org") || u.contains ("publicdomain"))) return false;
    if (u.contains ("/mark/")) return mode == 2;
    if (u.contains ("publicdomain") || u.contains ("/zero/")) return true;
    const auto kind = u.fromFirstOccurrenceOf ("/licenses/", false, false).upToFirstOccurrenceOf ("/", false, false);
    if (mode == 0) return kind == "by";                       // share-alike would force the licence onto the new song
    if (mode == 1) return kind.isNotEmpty() && ! kind.contains ("nd");
    return kind.isNotEmpty();
}

//==============================================================================
File Digger::dataFolder()
{
   #if JUCE_MAC
    auto f = File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Application Support/VELOURS/FACE B");
   #else
    auto f = File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("VELOURS/FACE B");
   #endif
    f.createDirectory(); return f;
}
File Digger::cacheFolder() { auto f = dataFolder().getChildFile ("cache"); f.createDirectory(); return f; }

bool Digger::get (const URL& url, MemoryBlock& out, const Stop& stop, int64 maxBytes, String& error, const String& range)
{
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        int status = 0;
        auto s = url.createInputStream (URL::InputStreamOptions (URL::ParameterHandling::inAddress).withConnectionTimeoutMs (12000).withNumRedirectsToFollow (6).withStatusCode (&status)
                                        .withExtraHeaders (String ("User-Agent: FACE-B/1.0 (audio plugin; https://github.com/lennyvaccaro-star)\r\nAccept: */*") + (range.isEmpty() ? String() : "\r\nRange: " + range))
                                        .withProgressCallback ([stop] (int, int) { return ! stop(); }));
        if (stop()) { error = "stopped"; return false; }
        if (s != nullptr && (status == 0 || (status >= 200 && status < 300)))
        {
            out.reset(); HeapBlock<char> b (65536);
            while (! s->isExhausted() && (int64) out.getSize() < maxBytes)
            {
                if (stop()) { error = "stopped"; return false; }
                const int n = s->read (b, 65536); if (n <= 0) break; out.append (b, (size_t) n);
            }
            if (out.getSize() > 0) return true;
        }
        error = status == 0 ? "No connection to archive.org" : status == 429 ? String ("archive.org asks to slow down, try again in a minute") : "archive.org answered " + String (status);
        if (status == 429 || status == 404 || status == 403) break;
        Thread::sleep (400);
    }
    return false;
}

static String firstOf (const var& v) { if (auto* a = v.getArray()) return a->isEmpty() ? String() : a->getFirst().toString(); return v.toString(); }

void Digger::parseSearch (const var& json, int licence, std::vector<RecordInfo>& out, int& numFound)
{
    const auto resp = json["response"]; numFound = (int) resp["numFound"];
    if (auto* docs = resp["docs"].getArray())
        for (auto& d : *docs)
        {
            RecordInfo r; r.id = d["identifier"].toString(); r.licenceUrl = firstOf (d["licenseurl"]);
            if (r.id.isEmpty() || ! licenceAllowed (r.licenceUrl, licence)) continue;
            r.title = firstOf (d["title"]); r.artist = firstOf (d["creator"]); r.year = firstOf (d["year"]); if (r.year.isEmpty()) r.year = firstOf (d["date"]).substring (0, 4); if (r.year.getIntValue() < 1890) r.year = {};
            r.downloads = (int) d["downloads"]; r.pageUrl = "https://archive.org/details/" + r.id; out.push_back (r);
        }
}

static double lengthSeconds (const String& s)
{
    if (! s.contains (":")) return s.getDoubleValue();
    double t = 0; for (auto& p : StringArray::fromTokens (s, ":", "")) t = t * 60 + p.getDoubleValue(); return t;
}

static String downloadUrl (const String& id, const String& name)
{
    StringArray parts; for (auto& x : StringArray::fromTokens (name, "/", "")) parts.add (URL::addEscapeChars (x, false));
    return "https://archive.org/download/" + id + "/" + parts.joinIntoString ("/");
}

// the sleeve uploaded with the record: never a waveform or a spectrogram made by the site
static String findCover (const var& meta)
{
    String best; int top = -100;
    if (auto* files = meta["files"].getArray())
        for (auto& f : *files)
        {
            const auto name = f["name"].toString(), low = name.toLowerCase(), fmt = f["format"].toString().toLowerCase(); const auto size = f["size"].toString().getLargeIntValue();
            if (! (low.endsWith (".jpg") || low.endsWith (".jpeg") || low.endsWith (".png"))) continue;
            if (f["source"].toString() != "original" || low.contains ("spectrogram") || low.contains ("waveform") || fmt.contains ("thumb") || low.contains ("__ia_thumb") || size < 6000 || size > 12000000) continue;
            int s = 0; for (auto* k : { "cover", "front", "folder", "artwork", "sleeve" }) if (low.contains (k)) s += 10; for (auto* k : { "back", "inlay", "tray", "inside", "disc", "label", "booklet" }) if (low.contains (k)) s -= 12;
            if (size > 600000) s -= 2; if (size > 3000000) s -= 4; if (s > top) { top = s; best = name; }
        }
    return best;
}

void Digger::chooseClip (RecordInfo& r, std::mt19937& g) // 46 seconds somewhere in the body of the song is all we need
{
    r.clipFrom = r.clipSize = 0; r.excerptStart = -1; const double len = r.seconds, want = 46; if (len <= want + 8 || r.fileSize <= 0) return;
    const double bps = (double) r.fileSize / len, lo = len * 0.12, hi = jmax (lo + 0.1, jmin (len * 0.8, len - 4) - want); r.clipFrom = (int64) ((lo + (hi - lo) * (double) (g() % 1000) / 1000.0) * bps); r.clipSize = (int64) (want * bps);
}

var Digger::toJson (const Entry& e)
{
    Array<var> a; const auto& i = e.info; const auto tail = [&] (const String& u) { return u.fromFirstOccurrenceOf ("/download/" + i.id + "/", false, false); };
    for (auto& v : std::initializer_list<var> { i.id, i.title, i.artist, i.year, i.licenceUrl, tail (i.fileUrl), tail (i.coverUrl), i.fileSize, roundToInt (i.seconds), i.downloads, std::round (e.bpm * 100) / 100, e.styles, e.regions }) a.add (v); return a;
}
void Digger::loadCatalogue (const File& f)
{
    const auto j = JSON::parse (f.loadFileAsString()); auto* all = j.getArray(); if (all == nullptr) return;
    for (auto& v : *all)
    {
        if (v.size() < 13) continue; Entry e; auto& i = e.info; i.id = v[0].toString(); i.title = v[1].toString(); i.artist = v[2].toString(); i.year = v[3].toString(); i.licenceUrl = v[4].toString(); const auto base = "https://archive.org/download/" + i.id + "/"; i.fileUrl = base + v[5].toString(); i.coverUrl = base + v[6].toString();
        i.fileSize = (int64) v[7]; i.seconds = (double) v[8]; i.downloads = (int) v[9]; e.bpm = (double) v[10]; e.styles = (int) v[11]; e.regions = (int) v[12]; i.pageUrl = "https://archive.org/details/" + i.id; if (e.bpm > 30) catalogue.push_back (std::move (e));
    }
}
bool Digger::fromCatalogue (const DigFilter& f, double bpm, RecordInfo& out, std::mt19937& g)
{
    const ScopedLock sl (poolLock); const auto memory = dataFolder().getChildFile ("heard.txt"); if (! heardLoaded) { heardLoaded = true; for (auto& l : StringArray::fromLines (memory.loadFileAsString())) if (l.isNotEmpty()) heard.insert (l); }
    auto suits = [&] (const Entry& e) { const int y = e.info.year.getIntValue(); return (f.style == 0 || (e.styles >> f.style & 1)) && (f.region == 0 || (e.regions >> f.region & 1)) && (f.yearFrom == 0 || (y >= f.yearFrom && y <= f.yearTo)) && (f.fame != 1 || e.info.downloads <= 1500) && (f.fame != 2 || e.info.downloads >= 10000) && licenceAllowed (e.info.licenceUrl, f.licence); };
    for (double tol : { 1.04, 1.07, 1.10 }) // closest tempi first, whatever the song's tempo is
    {
        std::vector<const Entry*> c; for (auto& e : catalogue) if (! heard.count (e.info.id) && (bpm <= 0 || faceb::stretchNeeded (e.bpm, bpm) <= tol) && suits (e)) c.push_back (&e);
        if (c.size() < (tol < 1.09 ? 5u : 1u)) continue; out = c[g() % c.size()]->info; chooseClip (out, g); heard.insert (out.id); seen.insert (out.id); memory.appendText (out.id + "\n"); return true;
    }
    return false; // corner exhausted: the live search takes over
}

bool Digger::pickTrack (const var& meta, RecordInfo& r, std::mt19937& rng, std::vector<RecordInfo>* siblings)
{
    const auto cover = findCover (meta); if (cover.isEmpty()) return false; // no sleeve, no dig
    r.coverUrl = downloadUrl (r.id, cover);
    struct C { String name, title, artist; int rank; int64 size; double len; }; std::vector<C> c; int best = 99;
    if (auto* files = meta["files"].getArray())
        for (auto& f : *files)
        {
            const auto name = f["name"].toString(), fmt = f["format"].toString().toLowerCase();
            if (! name.endsWithIgnoreCase (".mp3") || f["private"].toString() == "true") continue;
            const double len = lengthSeconds (f["length"].toString()); const auto size = f["size"].toString().getLargeIntValue();
            if (len < 40 || len > 900 || size > 40000000) continue;
            const double kbps = (double) size * 8 / 1000 / len; if (kbps < 150 || kbps > 340 || fmt.contains ("64kb")) continue; // thin MP3s sound crushed
            const int rank = kbps >= 220 ? 0 : 1; best = jmin (best, rank);
            c.push_back ({ name, f["title"].toString(), f["artist"].toString().isNotEmpty() ? f["artist"].toString() : f["creator"].toString(), rank, size, len });
        }
    c.erase (std::remove_if (c.begin(), c.end(), [best] (const C& x) { return x.rank != best; }), c.end());
    if (c.empty()) return false;
    std::shuffle (c.begin(), c.end(), rng); const auto album = r;
    auto fill = [&] (const C& p, RecordInfo& to)
    {
        if (p.title.isNotEmpty()) to.title = p.title; if (p.artist.isNotEmpty()) to.artist = p.artist; to.fileUrl = downloadUrl (to.id, p.name); const auto host = meta["d1"].toString(), dir = meta["dir"].toString(); to.direct = host.endsWith (".archive.org") && dir.startsWith ("/") ? "https://" + host + dir + "/" + to.fileUrl.fromFirstOccurrenceOf (to.id + "/", false, false) : String(); to.clipFrom = to.clipSize = 0;
        to.fileSize = p.size; to.seconds = p.len; chooseClip (to, rng);
    };
    fill (c[0], r);
    // other songs of the same album cost no extra question to the site
    if (siblings != nullptr) for (size_t i = 1; i < c.size() && i < 4; ++i) { auto q = album; fill (c[i], q); siblings->push_back (q); }
    return true;
}

File Digger::poolFile (const String& q) { return cacheFolder().getChildFile ("search_" + String::toHexString (q.hashCode64()) + ".json"); }

String Digger::refill (const DigFilter& f, const Stop& stop) // poolLock is held
{
    const auto q = f.query (poolRelax); const auto file = poolFile (q); constexpr int rows = 150; String error; int found = 0, dummy = 0;
    auto search = [&] (int page) -> bool
    {
        String u ("https://archive.org/advancedsearch.php?q="); u << URL::addEscapeChars (q, true);
        for (auto* k : { "identifier", "title", "creator", "year", "date", "licenseurl", "downloads" }) u << "&fl%5B%5D=" << k;
        u << "&rows=" << rows << "&page=" << page << "&output=json";
        MemoryBlock b; if (! get (URL (u), b, stop, 8000000, error)) return false;
        const auto j = JSON::parse (b.toString()); if (! j.isObject()) { error = "archive.org sent an unreadable answer"; return false; }
        parseSearch (j, f.licence, pool, found); file.replaceWithData (b.getData(), b.getSize()); return true;
    };
    auto clean = [&] { pool.erase (std::remove_if (pool.begin(), pool.end(), [this] (auto& r) { return seen.count (r.id) > 0; }), pool.end()); std::shuffle (pool.begin(), pool.end(), rng); };
    // the last search is remembered: the first dig of the day starts at once
    if (file.existsAsFile() && Time::getCurrentTime() - file.getLastModificationTime() < RelativeTime::days (10))
    {
        parseSearch (JSON::parse (file.loadFileAsString()), f.licence, pool, found); clean(); lastFound = found;
        if (pool.size() > 8) return {};
        pool.clear(); if (found > rows && search (1 + (int) (rng() % (unsigned) (jmin (found, 9800) / rows + 1)))) { clean(); if (! pool.empty()) return {}; }
    }
    pool.clear(); if (! search (1)) return error; lastFound = found;
    if (found > rows * 2) { pool.clear(); if (! search (1 + (int) (rng() % (unsigned) (jmin (found, 9800) / rows + 1)))) return error; }
    ignoreUnused (dummy); clean(); return {};
}

String Digger::findNext (const DigFilter& f, RecordInfo& out, bool& widened, const Stop& stop)
{
    String error ("Nothing in this corner, try other filters"); widened = false;
    for (int tries = 0; tries < 40; ++tries)
    {
        if (stop()) return "stopped"; RecordInfo r; std::mt19937 local;
        {
            const ScopedLock sl (poolLock);
            if (! poolValid || ! (poolFilter == f)) { pool.clear(); poolRelax = 0; poolFilter = f; poolValid = true; }
            if (pool.empty()) { const auto e = refill (f, stop); if (e.isNotEmpty()) return e; if (pool.empty()) { if (poolRelax < 3) { ++poolRelax; continue; } return error; } }
            if (tries > 0 && tries % 12 == 0 && poolRelax < 3) { ++poolRelax; pool.clear(); continue; } // too many dead ends: look a little wider
            widened = poolRelax > 0; r = pool.back(); pool.pop_back(); seen.insert (r.id); local.seed (rng());
        }
        if (r.fileUrl.isNotEmpty()) { out = r; return {}; }
        MemoryBlock b; if (! get (URL ("https://archive.org/metadata/" + URL::addEscapeChars (r.id, false)), b, stop, 8000000, error)) { if (error.startsWith ("No conn") || error == "stopped") return error; continue; }
        std::vector<RecordInfo> more; if (pickTrack (JSON::parse (b.toString()), r, local, &more)) { const ScopedLock sl (poolLock); if (poolFilter == f) for (auto& m : more) pool.insert (pool.begin() + (std::ptrdiff_t) (pool.size() - jmin (pool.size(), (size_t) (local() % 25))), m); out = r; return {}; }
        error = "Nothing playable found, try again";
    }
    return error;
}

// index of the first real MP3 frame: two headers in a row that agree
static size_t firstFrame (const uint8* d, size_t n)
{
    static const int br[] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 }, sr[] = { 44100, 48000, 32000, 0 };
    auto len = [&] (size_t i) -> size_t { if (i + 4 > n || d[i] != 0xff || (d[i + 1] & 0xfe) != 0xfa) return 0; const int b = br[d[i + 2] >> 4], s = sr[(d[i + 2] >> 2) & 3]; return b == 0 || s == 0 ? 0 : (size_t) (144000 * b / s + ((d[i + 2] >> 1) & 1)); };
    for (size_t i = 0; i + 8000 < n && i < 60000; ++i) if (const auto a = len (i)) if (const auto c = len (i + a)) if (len (i + a + c)) return i;
    return 0;
}

File Digger::coverFile (const RecordInfo& r) { return cacheFolder().getChildFile ("sleeve_" + String::toHexString ((r.isLocal() ? r.localPath : r.coverUrl).hashCode64()) + ".img"); }

bool Digger::fetchCover (const RecordInfo& r, const Stop& stop)
{
    const auto f = coverFile (r); if (f.existsAsFile()) return true; if (r.coverUrl.isEmpty()) return false;
    MemoryBlock b; String e; bool ok = false; for (int t = 0; t < 3 && ! ok && ! stop(); ++t) ok = get (URL (r.coverUrl), b, stop, 13000000, e); if (! ok) return false;
    auto i = ImageFileFormat::loadFrom (b.getData(), b.getSize()); if (! i.isValid() || i.getWidth() < 60) return false;
    const int side = jmin (i.getWidth(), i.getHeight()); const auto sq = i.getWidth() > i.getHeight() * 5 / 4 || i.getHeight() > i.getWidth() * 5 / 4 ? i.getClippedImage ({ (i.getWidth() - side) / 2, (i.getHeight() - side) / 2, side, side }) : i;
    f.deleteFile(); FileOutputStream o (f); PNGImageFormat png; return o.openedOk() && png.writeImageToStream (sq.rescaled (640, 640, Graphics::highResamplingQuality).convertedToFormat (Image::RGB), o);
}

// sleeve stored inside an MP3 (ID3v2 APIC), FLAC or M4A: find the picture by its own signature
void Digger::saveEmbeddedCover (const File& audio, const RecordInfo& r)
{
    const auto f = coverFile (r); if (f.existsAsFile()) return; auto done = [&] (Image i) { if (! i.isValid() || i.getWidth() < 60) return false; FileOutputStream o (f); PNGImageFormat png; return o.openedOk() && png.writeImageToStream (i.rescaled (640, 640, Graphics::highResamplingQuality).convertedToFormat (Image::RGB), o); };
    FileInputStream in (audio); if (! in.openedOk()) return; MemoryBlock b; in.readIntoMemoryBlock (b, 8000000); const auto* d = static_cast<const uint8*> (b.getData()); const size_t n = b.getSize();
    for (size_t i = 0; i + 16 < n; ++i)
    {
        const bool jpg = d[i] == 0xff && d[i + 1] == 0xd8 && d[i + 2] == 0xff && (d[i + 3] >= 0xe0 || d[i + 3] == 0xdb), png = std::memcmp (d + i, "\x89PNG\r\n\x1a\n", 8) == 0;
        if ((jpg || png) && done (ImageFileFormat::loadFrom (d + i, n - i))) return;
    }
    for (auto* name : { "cover.jpg", "folder.jpg", "front.jpg", "cover.png", "folder.png" }) if (done (ImageFileFormat::loadFrom (audio.getSiblingFile (name)))) return;
}

File Digger::clipFile (const RecordInfo& r) { return cacheFolder().getChildFile (String::toHexString ((r.fileUrl + String (r.clipFrom)).hashCode64()) + ".mp3"); }
String Digger::fetchPart (const RecordInfo& r, int64 offset, int64 size, MemoryBlock& b, const Stop& stop)
{
    String error; const bool part = size > 0; const auto range = part ? "bytes=" + String (r.clipFrom + offset) + "-" + String (r.clipFrom + offset + size - 1) : String(); const auto limit = part ? size : (int64) 45000000;
    if (r.direct.isNotEmpty() && get (URL (r.direct), b, stop, limit, error, range)) return {}; if (error == "stopped") return error;
    return get (URL (r.fileUrl), b, stop, limit, error, range) ? String() : error;
}
bool Digger::storeClip (const RecordInfo& r, const MemoryBlock& b)
{
    const auto out = clipFile (r); const size_t skip = r.clipSize > 0 ? firstFrame (static_cast<const uint8*> (b.getData()), b.getSize()) : 0;
    const auto tmp = out.getSiblingFile (out.getFileName() + String::toHexString (Random::getSystemRandom().nextInt())); return tmp.replaceWithData (static_cast<const char*> (b.getData()) + skip, b.getSize() - skip) && tmp.moveFileTo (out);
}

String Digger::fetch (const RecordInfo& r, File& out, const Stop& stop)
{
    if (r.isLocal()) { out = File (r.localPath); return out.existsAsFile() ? String() : "File not found: " + out.getFileName(); }
    out = clipFile (r); if (out.existsAsFile() && out.getSize() > 10000) { out.setLastAccessTime (Time::getCurrentTime()); return {}; }
    MemoryBlock b; if (auto e = fetchPart (r, 0, r.clipSize, b, stop); e.isNotEmpty()) return e;
    if (! storeClip (r, b)) return "Cannot write to disk";
    // keep the cache under ~1.5 GB
    auto files = cacheFolder().findChildFiles (File::findFiles, false, "*.mp3"); int64 total = 0; for (auto& x : files) total += x.getSize();
    if (total > 1500000000) { std::sort (files.begin(), files.end(), [] (auto& a, auto& c) { return a.getLastAccessTime() < c.getLastAccessTime(); }); for (auto& x : files) { if (total < 1200000000) break; if (x == out) continue; total -= x.getSize(); x.deleteFile(); } }
    return {};
}

#define MINIMP3_IMPLEMENTATION
#define MINIMP3_FLOAT_OUTPUT
#if defined(__GNUC__)
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wsign-conversion"
#endif
#include "minimp3.h"
#if defined(__GNUC__)
 #pragma GCC diagnostic pop
#endif

// one decoder for every platform: what is tested is what people hear
static double decodeMp3 (const MemoryBlock& b, AudioBuffer<float>& out, double maxSeconds)
{
    const auto* d = static_cast<const uint8*> (b.getData()); int left = (int) b.getSize(), rate = 0, n = 0; auto dec = std::make_unique<mp3dec_t>(); mp3dec_init (dec.get()); std::vector<float> pcm (MINIMP3_MAX_SAMPLES_PER_FRAME); std::array<std::vector<float>, 2> ch;
    if (left > 10 && std::memcmp (d, "ID3", 3) == 0) { const int skip = jmin (left, 10 + ((d[6] & 127) << 21 | (d[7] & 127) << 14 | (d[8] & 127) << 7 | (d[9] & 127))); d += skip; left -= skip; }
    while (left > 0)
    {
        mp3dec_frame_info_t i; const int got = mp3dec_decode_frame (dec.get(), d, left, pcm.data(), &i); if (i.frame_bytes <= 0) break; d += i.frame_bytes; left -= i.frame_bytes; if (got <= 0) continue;
        if (rate == 0) rate = i.hz; if (i.hz != rate) continue; for (int k = 0; k < got; ++k) { ch[0].push_back (pcm[(size_t) (k * i.channels)]); ch[1].push_back (pcm[(size_t) (k * i.channels + i.channels - 1)]); }
        n += got; if (n > maxSeconds * rate) break;
    }
    if (n == 0) return 0; out.setSize (2, n + 64); out.clear(); for (int c = 0; c < 2; ++c) out.copyFrom (c, 0, ch[(size_t) c].data(), n); return rate;
}

bool decodeMp3Memory (const MemoryBlock& m, faceb::Stereo& out)
{
    AudioBuffer<float> b; const double rate = decodeMp3 (m, b, 400); const int n = b.getNumSamples() - 64; if (rate <= 0 || n < rate * 4) return false; for (int c = 0; c < 2; ++c) { std::vector<float> in (b.getReadPointer (c), b.getReadPointer (c) + n); if (rate == faceb::kRate) out[(size_t) c] = std::move (in); else faceb::resample (in, out[(size_t) c], rate / faceb::kRate, (int) (n * faceb::kRate / rate)); } return true;
}

bool decodeAudio (const File& file, faceb::Stereo& out, double maxSeconds, String& error)
{
    AudioBuffer<float> b; double rate = 0; if (MemoryBlock m; file.hasFileExtension ("mp3") && file.loadFileAsData (m)) rate = decodeMp3 (m, b, maxSeconds); int n = b.getNumSamples() - 64;
    if (rate <= 0)
    {
        AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (file)); if (r == nullptr || r->sampleRate < 8000) { error = "This file cannot be read"; return false; }
        rate = r->sampleRate; n = (int) jmin ((double) r->lengthInSamples, maxSeconds * rate); b.setSize (2, n + 64); b.clear(); r->read (&b, 0, n, 0, true, true); if (r->numChannels == 1) b.copyFrom (1, 0, b, 0, 0, n);
    }
    if (n < rate * 4) { error = "This sound is too short"; return false; }
    const double ratio = rate / faceb::kRate; const int m = (int) (n / ratio);
    for (int c = 0; c < 2; ++c)
    {
        auto& o = out[(size_t) c];
        if (std::abs (ratio - 1) < 1e-9) o.assign (b.getReadPointer (c), b.getReadPointer (c) + n);
        else { std::vector<float> in (b.getReadPointer (c), b.getReadPointer (c) + n); faceb::resample (in, o, ratio, m); }
    }
    float pk = 0; for (auto& c : out) for (auto v : c) pk = jmax (pk, std::abs (v));
    if (pk < 1e-3f) { error = "This sound is silent"; return false; }
    const float g = 0.7f / pk; for (auto& c : out) for (auto& v : c) v *= g; // same level from one record to the next
    return true;
}
