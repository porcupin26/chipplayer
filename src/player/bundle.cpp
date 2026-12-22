#include "player/bundle.h"
#include "core/files.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <sstream>

struct EmbeddedFile { const char* name; const unsigned char *begin, *end; };
extern "C" const EmbeddedFile bundledFiles[];

namespace player {
namespace {
std::vector<uint8_t> embedded(const std::string& name) {
    for (const auto* f = bundledFiles; f->name; ++f) if (name == f->name) return {f->begin, f->end};
    return {};
}
std::string fileName(const std::string& path) { return path.substr(path.rfind('/') + 1); }
}

// Each line: file, title, author, song to begin with, lengths, and a second file it needs, with tabs between.
const std::vector<BundledTune>& bundledTunes() {
    static const auto all = [] {
        std::vector<BundledTune> tunes;
        const auto index = embedded("index.tsv");
        std::istringstream lines(std::string(index.begin(), index.end()));
        for (std::string line; std::getline(lines, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::vector<std::string> part(1);
            for (char c : line) if (c == '\t') part.emplace_back(); else part.back() += c;
            if (part.size() < 6) continue;
            BundledTune t{part[0], part[0].substr(0, part[0].find('/')), part[1], part[2], part[5], std::atoi(part[3].c_str()), {}};
            for (const char* p = part[4].c_str(); *p;) { // whole numbers and a fraction, whatever the system's locale says
                double value = 0, unit = 1;
                bool after = false;
                for (; *p && *p != ','; ++p) {
                    if (*p == '.') after = true;
                    else if (*p >= '0' && *p <= '9') { value = value * 10 + (*p - '0'); if (after) unit *= 10; }
                }
                t.lengths.push_back(value / unit);
                if (*p) ++p;
            }
            tunes.push_back(std::move(t));
        }
        std::stable_sort(tunes.begin(), tunes.end(), [](const auto& a, const auto& b) { return core::lower(a.title) < core::lower(b.title); });
        return tunes;
    }();
    return all;
}

std::shared_ptr<const Source> openBundled(size_t index) {
    const auto& t = bundledTunes().at(index);
    auto s = std::make_shared<Source>();
    s->name = fileName(t.file);
    s->data = embedded(t.file);
    if (!t.companion.empty()) s->others[core::lower(fileName(t.companion))] = embedded(t.companion);
    s->lengths = t.lengths;
    s->song = t.song;
    s->title = t.title;
    s->author = t.author;
    return s;
}
}
