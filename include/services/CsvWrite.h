#pragma once
// Общие помощники записи CSV (UTF-8, разделитель ';').
#include <cstdio>
#include <string>
#include <vector>

#include <wx/string.h>

namespace csvwrite {

// Литералы в exe — CP1251; в файлы пишем UTF-8
inline std::string U(const char* cp1251) {
    return wxString(cp1251).utf8_string();
}

inline std::string cell(const std::string& v) {
    bool quote = false;
    for (char c : v)
        if (c == ';' || c == '"' || c == '\n' || c == '\r') { quote = true; break; }
    if (!quote && !v.empty() && (v.front() == ' ' || v.back() == ' '))
        quote = true;
    if (!quote) return v;

    std::string out = "\"";
    for (char c : v) {
        if (c == '"') out += "\"\"";
        else out += c;
    }
    out += '"';
    return out;
}

inline std::string row(const std::vector<std::string>& cells) {
    std::string line;
    for (size_t i = 0; i < cells.size(); ++i) {
        if (i) line += ';';
        line += cell(cells[i]);
    }
    line += "\r\n";
    return line;
}

inline std::string num(double v, int digits) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", digits, v);
    return std::string(buf);
}

inline std::string numInt(int v) {
    return std::to_string(v);
}

} // namespace csvwrite
