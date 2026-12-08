// groovewrite (round 190wc): auditions "LYNX Groove" (core/LynxGroove.h) without the app — lists the genres and writes
// the pattern of a seed as a Standard MIDI File (drums on channel 10), so a loop can be heard in any DAW while the engine
// is still a prototype. The same seed, genre, bars, density, accent and mods always give the same file.
//
//   groovewrite --list
//   groovewrite --genre trap --seed "verano" --bars 4 --mods chorus,fill --grid out.mid
//   groovewrite --all /tmp/lyngroove --bars 2        (every genre, "<genre>-<seed>.mid")
//
// Development tool only (LYNX_BUILD_TOOLS); the app does not use it.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/LynxGroove.h"

namespace
{
using namespace lynx::lyngroove;

void put32 (std::vector<std::uint8_t>& out, std::uint32_t v)
{
    out.push_back ((std::uint8_t) (v >> 24));
    out.push_back ((std::uint8_t) (v >> 16));
    out.push_back ((std::uint8_t) (v >> 8));
    out.push_back ((std::uint8_t) v);
}

void put16 (std::vector<std::uint8_t>& out, std::uint16_t v)
{
    out.push_back ((std::uint8_t) (v >> 8));
    out.push_back ((std::uint8_t) v);
}

void putVar (std::vector<std::uint8_t>& out, std::uint32_t v)
{
    std::uint8_t bytes[5] {};
    int n = 0;
    bytes[n++] = (std::uint8_t) (v & 0x7F);
    while ((v >>= 7) != 0)
        bytes[n++] = (std::uint8_t) (0x80 | (v & 0x7F));
    while (n > 0)
        out.push_back (bytes[--n]);
}

struct Event
{
    int tick, order; // 0 = note off, 1 = note on (an off comes first at the same tick)
    std::uint8_t note, velocity;
};

bool writeMidi (const std::filesystem::path& file, const std::vector<Hit>& hits, int bpm, int ppq, std::string& error)
{
    std::vector<Event> events;
    events.reserve (hits.size() * 2);
    for (const auto& h : hits)
    {
        events.push_back ({ h.tick, 1, (std::uint8_t) h.note, (std::uint8_t) h.velocity });
        events.push_back ({ h.tick + h.duration, 0, (std::uint8_t) h.note, 0 });
    }
    std::stable_sort (events.begin(), events.end(), [] (const Event& a, const Event& b) {
        return a.tick != b.tick ? a.tick < b.tick : a.order < b.order;
    });

    std::vector<std::uint8_t> track;
    // track name, tempo and 4/4
    const std::string name = "LYNX Groove";
    putVar (track, 0);
    track.insert (track.end(), { 0xFF, 0x03, (std::uint8_t) name.size() });
    track.insert (track.end(), name.begin(), name.end());
    const auto usPerQuarter = (std::uint32_t) std::lround (60000000.0 / (double) std::clamp (bpm, 20, 400));
    putVar (track, 0);
    track.insert (track.end(), { 0xFF, 0x51, 0x03, (std::uint8_t) (usPerQuarter >> 16), (std::uint8_t) (usPerQuarter >> 8),
                                 (std::uint8_t) usPerQuarter });
    putVar (track, 0);
    track.insert (track.end(), { 0xFF, 0x58, 0x04, 4, 2, 24, 8 });

    int last = 0;
    for (const auto& e : events)
    {
        putVar (track, (std::uint32_t) std::max (0, e.tick - last));
        last = e.tick;
        track.push_back (e.order == 1 ? 0x99 : 0x89); // channel 10 (0-based 9)
        track.push_back (e.note & 0x7F);
        track.push_back (e.velocity & 0x7F);
    }
    putVar (track, 0);
    track.insert (track.end(), { 0xFF, 0x2F, 0x00 });

    std::vector<std::uint8_t> midi { 'M', 'T', 'h', 'd' };
    put32 (midi, 6);
    put16 (midi, 0); // format 0: one track
    put16 (midi, 1);
    put16 (midi, (std::uint16_t) std::clamp (ppq, 24, 960));
    midi.insert (midi.end(), { 'M', 'T', 'r', 'k' });
    put32 (midi, (std::uint32_t) track.size());
    midi.insert (midi.end(), track.begin(), track.end());

    std::ofstream out (file, std::ios::binary);
    if (! out)
    {
        error = "cannot write " + file.string();
        return false;
    }
    out.write ((const char*) midi.data(), (std::streamsize) midi.size());
    if (! out)
    {
        error = "cannot write " + file.string();
        return false;
    }
    return true;
}

void printGrid (const Pattern& pattern)
{
    std::printf ("\n");
    for (int piece = 0; piece < pieceCount; ++piece)
    {
        bool any = false;
        for (int i = 0; i < pattern.steps(); ++i)
            any = any || pattern.cell[(std::size_t) piece][(std::size_t) i].on();
        if (! any)
            continue;
        std::printf ("%-12s ", pieceInfo (piece).name);
        for (int bar = 0; bar < pattern.bars; ++bar)
        {
            std::printf ("|");
            for (int s = 0; s < stepsPerBar; ++s)
            {
                const auto& c = pattern.cell[(std::size_t) piece][(std::size_t) (bar * stepsPerBar + s)];
                std::printf ("%c", c.on() ? (c.ghost ? 'x' : 'X') : '.');
            }
        }
        std::printf ("|\n");
    }
    std::printf ("\n");
}

std::uint32_t parseMods (std::string_view text)
{
    std::uint32_t mods = 0;
    std::size_t start = 0;
    while (start <= text.size())
    {
        const auto at = text.find (',', start);
        const auto end = at == std::string_view::npos ? text.size() : at;
        auto word = text.substr (start, end - start);
        while (! word.empty() && word.front() == ' ')
            word.remove_prefix (1);
        while (! word.empty() && word.back() == ' ')
            word.remove_suffix (1);
        if (word == "ghost") mods |= modGhost;
        else if (word == "halftime" || word == "half-time") mods |= modHalfTime;
        else if (word == "shuffle") mods |= modShuffle;
        else if (word == "syncopated" || word == "sincopado") mods |= modSyncopado;
        else if (word == "fill") mods |= modFill;
        else if (word == "verse" || word == "verso") mods |= modVerso;
        else if (word == "chorus" || word == "coro") mods |= modCoro;
        else if (word == "16ths" || word == "sixteenths") mods |= modSixteenths;
        else if (word == "8ths" || word == "eighths") mods |= modEighths;
        else if (! word.empty())
            std::printf ("ignoring unknown modifier \"%.*s\"\n", (int) word.size(), word.data());
        if (at == std::string_view::npos)
            break;
        start = at + 1;
    }
    return mods;
}

int use (bool ok, const char* message = nullptr)
{
    if (message != nullptr)
        std::printf ("%s\n", message);
    std::printf ("  groovewrite --list\n"
                 "  groovewrite [--genre ID] [--seed TEXT] [--bars 1-8] [--density 0-100] [--accent 0-100]\n"
                 "              [--mods ghost,halftime,shuffle,syncopated,fill,verse,chorus,16ths,8ths] [--ppq 480] [--grid]\n"
                 "              [file.mid]\n"
                 "  groovewrite --all DIR [--seed TEXT] [same options]   (every genre)\n");
    return ok ? 0 : 2;
}
} // namespace

int main (int argc, char** argv)
{
    const auto genres = GenreSet::builtin();
    if (genres.genres.empty())
    {
        std::printf ("the embedded genre table did not parse\n");
        return 1;
    }

    bool list = false, grid = false;
    std::string genreId = "trap", seed = "1", allDir, outFile;
    int bars = 2, density = 50, accent = 50, ppq = 480;
    std::uint32_t mods = 0;

    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        const auto value = [&] () -> std::string { return i + 1 < argc ? argv[++i] : std::string(); };
        if (arg == "--list") list = true;
        else if (arg == "--grid") grid = true;
        else if (arg == "--genre") genreId = value();
        else if (arg == "--seed") seed = value();
        else if (arg == "--bars") bars = std::atoi (value().c_str());
        else if (arg == "--density") density = std::atoi (value().c_str());
        else if (arg == "--accent") accent = std::atoi (value().c_str());
        else if (arg == "--mods") mods = parseMods (value());
        else if (arg == "--ppq") ppq = std::atoi (value().c_str());
        else if (arg == "--all") allDir = value();
        else if (arg == "--help" || arg == "-h") return use (true);
        else if (! arg.empty() && arg.front() != '-') outFile = arg;
        else return use (false, ("unknown option " + arg).c_str());
    }

    if (list)
    {
        for (const auto& family : genres.families())
        {
            std::printf ("%s\n", family.c_str());
            for (const auto* g : genres.inFamily (family))
                std::printf ("  %-14s %3d BPM  swing %2d  human %2d  %-9s %s\n", g->id.c_str(), g->bpm, g->swing, g->human,
                             accentId (g->accent), g->name.c_str());
        }
        std::printf ("\n%zu genres, %zu families\n", genres.genres.size(), genres.families().size());
        return 0;
    }

    const auto writeOne = [&] (const Genre& genre, const std::filesystem::path& file) {
        Spec spec;
        spec.genre = genres.indexOf (genre.id);
        spec.seed = seed;
        spec.bars = std::clamp (bars, 1, maxBars);
        spec.density = std::clamp (density, 0, 100);
        spec.accent = std::clamp (accent, 0, 100);
        spec.mods = mods;
        const auto pattern = generate (spec, genres);
        const auto filePpq = std::clamp (ppq, 24, 960);
        const auto performance = hits (pattern, spec, genres, filePpq);
        if (grid)
        {
            std::printf ("%s (%s) · %s\n", genre.name.c_str(), genre.id.c_str(), modsToText (mods).c_str());
            printGrid (pattern);
        }
        std::string error;
        if (! writeMidi (file, performance, genre.bpm, filePpq, error))
        {
            std::printf ("%s\n", error.c_str());
            return false;
        }
        std::printf ("%-14s %-22s %3d BPM  seed \"%s\"  %d bars  density %3d  accent %3d  %-30s %3d hits  %s\n",
                     genre.id.c_str(), genre.name.c_str(), genre.bpm, seed.c_str(), spec.bars, spec.density, spec.accent,
                     modsToText (mods).c_str(), (int) performance.size(), file.string().c_str());
        return true;
    };

    if (! allDir.empty())
    {
        std::error_code ec;
        std::filesystem::create_directories (allDir, ec);
        if (ec)
        {
            std::printf ("cannot create %s: %s\n", allDir.c_str(), ec.message().c_str());
            return 1;
        }
        auto safeSeed = seed;
        for (auto& c : safeSeed)
            if (! std::isalnum ((unsigned char) c))
                c = '-';
        for (const auto* genre : genres.listed())
        {
            auto name = genre->id;
            std::replace (name.begin(), name.end(), ' ', '-');
            if (! writeOne (*genre, std::filesystem::path (allDir) / (name + "-" + safeSeed + ".mid")))
                return 1;
        }
        return 0;
    }

    const auto* genre = genres.find (genreId);
    if (genre == nullptr)
    {
        std::printf ("no genre \"%s\" (groovewrite --list shows them)\n", genreId.c_str());
        return 2;
    }
    if (outFile.empty())
        outFile = genreId + "-" + seed + ".mid";
    return writeOne (*genre, outFile) ? 0 : 1;
}
