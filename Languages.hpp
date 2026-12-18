#pragma once
#include <string>
#include <vector>
#include <algorithm>
#include <string_view>

namespace lang {
inline std::string key(std::string tag) {
    for (auto& c : tag) {
        if (c == '_') c = '-';
        if ('A' <= c && c <= 'Z') c += 'a'-'A';
        if (!(('a' <= c && c <= 'z') || ('0' <= c && c <= '9') || c == '-')) return {};
    }
    return tag;
}
inline bool compatible(std::string ocr, std::string voice) {
    ocr = key(ocr);
    voice = key(voice);
    if (ocr.empty() || voice.empty()) return false;
    if (ocr == voice) return true;
    // Only these explicit script/region correspondences are allowed.
    if (ocr == "zh-hans") return voice == "zh-cn" || voice == "zh-hans-cn";
    if (ocr == "zh-hant") return voice == "zh-tw" || voice == "zh-hant-tw";
    return false;
}
struct Pair { std::string ocr, locale, id; };
inline int first(const std::vector<Pair>& menu, const std::string& tag) {
    for (size_t i=0; i<menu.size(); ++i)
        if (key(menu[i].ocr)==key(tag)) return int(i);
    return -1;
}
inline bool verified(const Pair& p, const std::string& actual, const std::string& locale) {
    return !actual.empty() && actual == p.id && key(locale)==key(p.locale)
        && compatible(p.ocr,locale);
}
enum class Route { skip, primary, secondary };
// Closed ru/en alphabet heuristic. Never guess between different scripts.
inline Route choose(std::u16string_view text, bool dual) {
    bool ru=false, en=false, content=false;
    for (char16_t c : text) {
        if (c <= 32 || c==0xa0) continue;
        content=true;
        if (!dual) return Route::primary;
        if ((c>=u'А' && c<=u'я') || c==u'ё'||c==u'Ё') ru=true;
        else if ((c>=u'A' && c<=u'Z') || (c>=u'a' && c<=u'z')) en=true;
        else if (c>126 && !(c>=0x2010 && c<=0x2026) && c!=u'«' && c!=u'»' && c!=u'№')
            return Route::skip;
    }
    if (!content || ru==en) return Route::skip;
    return ru ? Route::primary : Route::secondary;
}
enum class State { failure, empty, ready };
inline State state(bool ok, size_t count) {
    return !ok ? State::failure : count ? State::ready : State::empty;
}
}
