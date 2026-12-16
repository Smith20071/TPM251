#pragma once
// ============================================================
//  Общие помощники для чтения CSV-справочников.
//  Вынесены отдельно, чтобы импортёр комплекта и старый
//  импорт шаблонов читали файлы одинаково.
// ============================================================
#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

#include <wx/ffile.h>
#include <wx/string.h>

#include "utils/Logger.h"

namespace csvutil {

// Чтение файла с автоопределением кодировки (UTF-8 с BOM, UTF-8, CP1251 -> UTF-8)
inline std::string readFileEncoded(const std::string& path, bool& ok) {
    ok = false;

    wxFFile file(wxString::FromUTF8(path.c_str()), "rb");
    if (!file.IsOpened()) {
        Logger::error("CSV: не удалось открыть файл: " + path);
        return "";
    }

    const wxFileOffset len = file.Length();
    if (len <= 0) {
        file.Close();
        Logger::error("CSV: файл пустой: " + path);
        return "";
    }

    std::string raw;
    raw.resize(static_cast<size_t>(len));
    const size_t readBytes = file.Read(raw.data(), static_cast<size_t>(len));
    file.Close();

    if (readBytes != static_cast<size_t>(len)) {
        Logger::error("CSV: ошибка чтения файла: " + path);
        return "";
    }

    if (raw.size() >= 3 &&
        static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF) {
        ok = true;
        return raw.substr(3);
    }

    bool isUtf8 = true;
    for (size_t i = 0; i < raw.size() && isUtf8; ) {
        unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c < 0x80) { ++i; continue; }
        int extra = 0;
        if ((c & 0xE0) == 0xC0) extra = 1;
        else if ((c & 0xF0) == 0xE0) extra = 2;
        else if ((c & 0xF8) == 0xF0) extra = 3;
        else { isUtf8 = false; break; }
        if (i + extra >= raw.size()) { isUtf8 = false; break; }
        for (int j = 1; j <= extra; ++j) {
            if ((static_cast<unsigned char>(raw[i + j]) & 0xC0) != 0x80) {
                isUtf8 = false;
                break;
            }
        }
        i += extra + 1;
    }

    if (isUtf8) {
        ok = true;
        return raw;
    }

    // CP1251 -> UTF-8
    static const wchar_t cp1251_table[128] = {
        0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021,
        0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F,
        0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
        0x0098, 0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F,
        0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6, 0x00A7,
        0x0401, 0x00A9, 0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407,
        0x00B0, 0x00B1, 0x0406, 0x0456, 0x0491, 0x00B5, 0x00B6, 0x00B7,
        0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457,
        0x0410, 0x0411, 0x0412, 0x0413, 0x0414, 0x0415, 0x0416, 0x0417,
        0x0418, 0x0419, 0x041A, 0x041B, 0x041C, 0x041D, 0x041E, 0x041F,
        0x0420, 0x0421, 0x0422, 0x0423, 0x0424, 0x0425, 0x0426, 0x0427,
        0x0428, 0x0429, 0x042A, 0x042B, 0x042C, 0x042D, 0x042E, 0x042F,
        0x0430, 0x0431, 0x0432, 0x0433, 0x0434, 0x0435, 0x0436, 0x0437,
        0x0438, 0x0439, 0x043A, 0x043B, 0x043C, 0x043D, 0x043E, 0x043F,
        0x0440, 0x0441, 0x0442, 0x0443, 0x0444, 0x0445, 0x0446, 0x0447,
        0x0448, 0x0449, 0x044A, 0x044B, 0x044C, 0x044D, 0x044E, 0x044F
    };

    std::string out;
    out.reserve(raw.size() * 2);
    for (unsigned char c : raw) {
        if (c < 0x80) {
            out.push_back(static_cast<char>(c));
        } else {
            wchar_t wc = cp1251_table[c - 0x80];
            if (wc < 0x800) {
                out.push_back(static_cast<char>(0xC0 | (wc >> 6)));
                out.push_back(static_cast<char>(0x80 | (wc & 0x3F)));
            } else {
                out.push_back(static_cast<char>(0xE0 | (wc >> 12)));
                out.push_back(static_cast<char>(0x80 | ((wc >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (wc & 0x3F)));
            }
        }
    }
    ok = true;
    return out;
}

// Разбор строки CSV с кавычками
inline std::vector<std::string> parseLine(const std::string& line, char delimiter) {
    std::vector<std::string> out;
    std::string current;
    bool inQuotes = false;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (inQuotes) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    current.push_back('"');
                    ++i;
                } else {
                    inQuotes = false;
                }
            } else {
                current.push_back(c);
            }
        } else {
            if (c == '"') {
                inQuotes = true;
            } else if (c == delimiter) {
                out.push_back(current);
                current.clear();
            } else {
                current.push_back(c);
            }
        }
    }
    out.push_back(current);
    return out;
}

inline std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

inline int toInt(const std::string& s) {
    std::string t = trim(s);
    if (t.empty()) return 0;
    try { return static_cast<int>(std::stod(t)); } catch (...) { return 0; }
}

inline double toDouble(const std::string& s) {
    std::string t = trim(s);
    std::replace(t.begin(), t.end(), ',', '.');
    if (t.empty()) return 0.0;
    try { return std::stod(t); } catch (...) { return 0.0; }
}

// Нормализация имени колонки: только буквы и цифры, без знака «°»,
// в нижнем регистре. Кириллица в UTF-8 — двухбайтовые последовательности,
// поэтому верхний регистр приводим вручную: А..Я -> а..я, Ё -> ё.
inline std::string normHeader(const std::string& s) {
    std::string out;
    size_t i = 0;
    while (i < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[i]);

        // «°» (UTF-8: C2 B0) выбрасываем
        if (c == 0xC2 && i + 1 < s.size() &&
            static_cast<unsigned char>(s[i + 1]) == 0xB0) {
            i += 2;
            continue;
        }

        if (c >= 0x80) {
            size_t n = 1;
            if ((c & 0xE0) == 0xC0) n = 2;
            else if ((c & 0xF0) == 0xE0) n = 3;
            else if ((c & 0xF8) == 0xF0) n = 4;
            if (i + n > s.size()) break;

            if (n == 2) {
                const unsigned char c2 = static_cast<unsigned char>(s[i + 1]);
                if (c == 0xD0 && c2 >= 0x90 && c2 <= 0x9F) {        // А..П -> а..п
                    out.push_back(static_cast<char>(0xD0));
                    out.push_back(static_cast<char>(c2 + 0x20));
                } else if (c == 0xD0 && c2 >= 0xA0 && c2 <= 0xAF) { // Р..Я -> р..я
                    out.push_back(static_cast<char>(0xD1));
                    out.push_back(static_cast<char>(c2 - 0x20));
                } else if (c == 0xD0 && c2 == 0x81) {               // Ё -> ё
                    out.push_back(static_cast<char>(0xD1));
                    out.push_back(static_cast<char>(0x91));
                } else {
                    out.append(s, i, 2);
                }
            } else {
                out.append(s, i, n);
            }
            i += n;
            continue;
        }

        if (std::isalnum(c)) out.push_back(static_cast<char>(std::tolower(c)));
        ++i;
    }
    return out;
}

// Поиск индекса колонки по списку допустимых имён.
// Сравнение идёт в wxString: литералы в exe — CP1251, а заголовки в файле — UTF-8,
// поэтому сравнивать std::string напрямую нельзя.
inline int findCol(const std::vector<std::string>& header,
                   std::initializer_list<const char*> names) {
    for (size_t i = 0; i < header.size(); ++i) {
        const wxString h = wxString::FromUTF8(normHeader(header[i]).c_str());
        for (const char* n : names) {
            if (h == wxString(n)) return static_cast<int>(i);
        }
    }
    return -1;
}

// Загрузить таблицу CSV: заголовок + строки. Ошибка — в error.
inline bool loadTable(const std::string& path,
                      std::vector<std::string>& header,
                      std::vector<std::vector<std::string>>& rows,
                      std::string& error) {
    header.clear();
    rows.clear();

    bool ok = false;
    const std::string content = readFileEncoded(path, ok);
    if (!ok) {
        error = "не удалось прочитать файл";
        return false;
    }

    char delimiter = ';';
    const size_t firstLineEnd = content.find('\n');
    if (firstLineEnd != std::string::npos) {
        const std::string firstLine = content.substr(0, firstLineEnd);
        if (firstLine.find(';') == std::string::npos &&
            firstLine.find('\t') != std::string::npos) {
            delimiter = '\t';
        }
    }

    // Разбор всего файла разом, а не по строкам: примечания часто
    // многострочные, и поле в кавычках может содержать перевод строки.
    std::string field;
    std::vector<std::string> cells;
    bool inQuotes = false;
    bool haveHeader = false;

    auto finishField = [&]() {
        cells.push_back(trim(field));
        field.clear();
    };
    auto finishRow = [&]() {
        finishField();

        bool any = false;
        for (const auto& c : cells)
            if (!c.empty()) { any = true; break; }

        if (any) {
            if (!haveHeader) {
                haveHeader = true;
                header = cells;
            } else {
                rows.push_back(cells);
            }
        }
        cells.clear();
    };

    for (size_t i = 0; i < content.size(); ++i) {
        const char c = content[i];
        if (inQuotes) {
            if (c == '"') {
                if (i + 1 < content.size() && content[i + 1] == '"') {
                    field.push_back('"');
                    ++i;
                } else {
                    inQuotes = false;
                }
            } else {
                field.push_back(c);
            }
        } else {
            if (c == '"')          inQuotes = true;
            else if (c == delimiter) finishField();
            else if (c == '\n')      finishRow();
            else if (c == '\r')      { /* перевод строки CRLF */ }
            else                     field.push_back(c);
        }
    }
    if (!field.empty() || !cells.empty())
        finishRow();

    if (!haveHeader) {
        error = "файл пустой";
        return false;
    }
    return true;
}

} // namespace csvutil
