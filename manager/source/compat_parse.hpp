// The games each figure works in, from amiiboapi.org's ?showgames answer, as kCompatFile's text.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace compat {

/// The array of "key" in j within [from, to), brackets included; empty when missing. Strings may hold brackets.
inline std::string arrayOf(const std::string& j, const char* key, size_t from, size_t to) {
    size_t p = j.find(std::string("\"") + key + "\"", from);
    if (p >= to) return "";
    p = j.find('[', p);
    if (p >= to) return "";
    int depth = 0;
    bool text = false;
    for (size_t i = p; i < to; i++) {
        const char c = j[i];
        if (text) {
            if (c == '\\') i++;
            else if (c == '"') text = false;
        } else if (c == '"') text = true;
        else if (c == '[') depth++;
        else if (c == ']' && --depth == 0) return j.substr(p, i - p + 1);
    }
    return "";
}

/// field(object text, key) reads a string value. Returns the number of games.
template <class Field>
int toText(const std::string& j, Field field, std::string& out) {
    std::map<uint64_t, std::vector<std::string>> games;
    std::map<std::string, std::string> names;
    // each figure's object starts with "amiiboSeries" (the keys are in alphabetical order)
    const std::string start = "\"amiiboSeries\"";
    for (size_t p = j.find(start); p != std::string::npos;) {
        const size_t next = j.find(start, p + start.size()), end = next == std::string::npos ? j.size() : next;
        const std::string figure = j.substr(p, end - p);
        const std::string id = field(figure, "head") + field(figure, "tail"), name = field(figure, "name");
        p = next;
        if (id.size() != 16 || id.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos || name.empty()) continue;
        for (const char* system : {"gamesSwitch", "gamesSwitch2"}) {
            const std::string list = arrayOf(figure, system, 0, figure.size());
            for (size_t g = list.find("\"gameID\""); g != std::string::npos; g = list.find("\"gameID\"", g + 1)) {
                const std::string ids = arrayOf(list, "gameID", g, list.size());
                for (size_t q = ids.find('"'); q != std::string::npos;) {
                    const size_t e = ids.find('"', q + 1);
                    if (e == std::string::npos) break;
                    const uint64_t key = std::strtoull(ids.substr(q + 1, e - q - 1).c_str(), nullptr, 16) & 0x00FFFFFFFFFFF000ull;
                    std::vector<std::string>& v = games[key];
                    if (key && (v.empty() || v.back() != id)) v.push_back(id);
                    names[id] = name;
                    q = ids.find('"', e + 1);
                }
            }
        }
    }
    games.erase(0);
    out.clear();
    for (const auto& [key, ids] : games) {
        char b[32];
        std::snprintf(b, sizeof(b), "G\t%016llx\t", (unsigned long long)key);
        out += b;
        for (size_t i = 0; i < ids.size(); i++) out += (i ? " " : "") + ids[i];
        out += "\n";
    }
    for (const auto& [id, name] : names) out += "F\t" + id + "\t" + name + "\n";
    return (int)games.size();
}

}   // namespace compat
