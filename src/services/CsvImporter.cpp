#include "services/CsvImporter.h"
#include "utils/Logger.h"
#include <sstream>
#include <algorithm>
#include <cctype>
#include <wx/string.h>
#include <wx/ffile.h>

// ============================================================
//  Конструктор
// ============================================================
CsvImporter::CsvImporter(Database& db,
                         DefaultRepository&  defaults,
                         MaterialRepository& materials,
                         ModeRepository&     modes,
                         CoolingRepository&  coolings)
    : db_(db)
    , defaults_(defaults)
    , materials_(materials)
    , modes_(modes)
    , coolings_(coolings)
{
}

// ============================================================
//  Вспомогательные функции
// ============================================================
namespace {

// Чтение файла с автоопределением кодировки (UTF-8 с BOM или CP1251)
std::string readFileWithEncoding(const std::string& path, bool& ok) {
    ok = false;

    // Принимаем путь в UTF-8, конвертируем в wxString (Unicode) для wxFFile
    wxFFile file(wxString::FromUTF8(path.c_str()), "rb");
    if (!file.IsOpened()) {
        Logger::error("CsvImporter: не удалось открыть файл (проверьте путь и кодировку): " + path);
        return "";
    }

    wxFileOffset len = file.Length();
    if (len <= 0) {
        file.Close();
        Logger::error("CsvImporter: файл пустой или недоступен: " + path);
        return "";
    }

    std::string raw;
    raw.resize(static_cast<size_t>(len));

    size_t readBytes = file.Read(raw.data(), static_cast<size_t>(len));
    file.Close();

    if (readBytes != static_cast<size_t>(len)) {
        Logger::error("CsvImporter: ошибка чтения файла (прочитано " +
                      std::to_string(readBytes) + " из " + std::to_string(len) + " байт): " + path);
        return "";
    }

    // Проверка BOM UTF-8
    if (raw.size() >= 3 &&
        static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF) {
        ok = true;
        return raw.substr(3);
    }

    // Проверка на валидность UTF-8 (эвристика).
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

    // Конвертация CP1251 -> UTF-8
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
std::vector<std::string> parseCsvLine(const std::string& line, char delimiter) {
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

// Парсинг целого
int parseI(const std::string& s) {
    if (s.empty()) return 0;
    try { return std::stoi(s); } catch (...) { return 0; }
}

// Парсинг double (с заменой запятой на точку)
double parseD(const std::string& s) {
    if (s.empty()) return 0.0;
    std::string tmp = s;
    std::replace(tmp.begin(), tmp.end(), ',', '.');
    try { return std::stod(tmp); } catch (...) { return 0.0; }
}

} // namespace

// ============================================================
//  Чтение файла
// ============================================================
bool CsvImporter::readFile(const std::string& filePath,
                           std::vector<ParsedRow>& out,
                           ImportReport& report) {
    out.clear();

    bool ok = false;
    std::string content = readFileWithEncoding(filePath, ok);
    if (!ok) {
        last_error_ = "Не удалось открыть или прочитать файл: " + filePath;
        Logger::error("CsvImporter: " + last_error_);
        report.errors++;
        report.errorMessages.push_back(wxString::FromUTF8(last_error_));
        return false;
    }

    // Определение разделителя (пробуем первую строку)
    char delimiter = ';';
    size_t firstLineEnd = content.find('\n');
    if (firstLineEnd != std::string::npos) {
        std::string firstLine = content.substr(0, firstLineEnd);
        if (firstLine.find(';') == std::string::npos &&
            firstLine.find('\t') != std::string::npos) {
            delimiter = '\t';
        }
    }

    std::istringstream stream(content);
    std::string line;
    int lineNumber = 0;
    bool headerSkipped = false;

    while (std::getline(stream, line)) {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.find_first_not_of(" \t;") == std::string::npos) continue;

        if (!headerSkipped) {
            headerSkipped = true;
            continue;
        }

        auto cols = parseCsvLine(line, delimiter);

        if (cols.size() < 7) {
            report.errors++;
            report.errorMessages.push_back(wxString::Format(
                "Строка %d: слишком мало колонок (%d)", lineNumber, (int)cols.size()));
            continue;
        }

        ParsedRow row;
        row.lineNumber = lineNumber;
        
        row.material = cols[0];
        row.gost     = cols[1];
        row.group    = cols[2];
        row.mode     = cols[3];
        row.cooling  = cols[4];
        row.name     = cols[5];
        
        if (cols.size() > 31)
            row.notes = cols[31];

        // 5 шагов по 5 параметров
        for (int i = 0; i < 5; ++i) {
            int base = 6 + i * 5;
            if (base + 4 >= (int)cols.size()) break;

            DefaultStep s;
            s.number     = i + 1;
            s.temp       = parseI(cols[base + 0]);
            s.min_rate   = parseI(cols[base + 1]);
            s.coeff_rate = parseD(cols[base + 2]);
            s.min_hold   = parseI(cols[base + 3]);
            s.coeff_hold = parseD(cols[base + 4]);

            if (s.temp > 0) {
                row.steps.push_back(s);
            }
        }

        if (row.material.empty() || row.mode.empty() || row.cooling.empty()) {
            report.errors++;
            report.errorMessages.push_back(wxString::Format(
                "Строка %d: не заполнены Марка/Операция/Среда", lineNumber));
            continue;
        }

        if (row.name.empty()) {
            report.skippedDefaults++;
            report.errorMessages.push_back(wxString::Format(
                "Строка %d: пустое имя шаблона, пропущено", lineNumber));
            continue;
        }

        out.push_back(std::move(row));
    }

    return true;
}

// ============================================================
//  Разрешение справочников
// ============================================================
int CsvImporter::resolveMaterial(const std::string& name,
                                 const std::string& gost,
                                 const std::string& group,
                                 ImportReport& report) {
    std::vector<Material> list;
    if (materials_.listAll(list)) {
        for (const auto& m : list) {
            if (m.name == name) return m.id;
        }
    }

    Material m;
    m.name = name;
    m.gost = gost;
    m.group_name = group;
    if (materials_.insert(m)) {
        report.createdMaterials++;
        return m.id;
    }
    return -1;
}

int CsvImporter::resolveMode(const std::string& name, ImportReport& report) {
    std::vector<Mode> list;
    if (modes_.listAll(list)) {
        for (const auto& m : list) {
            if (m.name == name) return m.id;
        }
    }

    Mode m;
    m.name = name;
    if (modes_.insert(m)) {
        report.createdModes++;
        return m.id;
    }
    return -1;
}

int CsvImporter::resolveCooling(const std::string& name, ImportReport& report) {
    std::vector<Cooling> list;
    if (coolings_.listAll(list)) {
        for (const auto& c : list) {
            if (c.name == name) return c.id;
        }
    }

    Cooling c;
    c.name = name;
    if (coolings_.insert(c)) {
        report.createdCoolings++;
        return c.id;
    }
    return -1;
}

// ============================================================
//  Предпросмотр (только чтение)
// ============================================================
bool CsvImporter::previewRows(const std::string& filePath,
                              std::vector<ParsedRow>& outRows,
                              ImportReport& outReport) {
    return readFile(filePath, outRows, outReport);
}

// ============================================================
//  Импорт
// ============================================================
bool CsvImporter::run(const std::string& filePath,
                      DuplicateMode duplicateMode,
                      ImportReport& report) {
    std::vector<ParsedRow> rows;
    if (!readFile(filePath, rows, report)) return false;

    for (const auto& row : rows) {
        int mid   = resolveMaterial(row.material, row.gost, row.group, report);
        int modid = resolveMode(row.mode, report);
        int cid   = resolveCooling(row.cooling, report);

        if (mid < 0 || modid < 0 || cid < 0) {
            report.errors++;
            report.errorMessages.push_back(wxString::Format(
                "Строка %d: не удалось создать/найти справочники", row.lineNumber));
            continue;
        }

        Default existing;
        bool exists = defaults_.findByName(row.name, existing);

        Default d;
        d.name        = row.name;
        d.material_id = mid;
        d.mode_id     = modid;
        d.cooling_id  = cid;
        d.notes       = row.notes;
        d.steps       = row.steps;

        if (exists) {
            if (duplicateMode == DuplicateMode::SkipAll) {
                report.skippedDefaults++;
                continue;
            }
            d.id = existing.id;
            if (!defaults_.update(d)) {
                report.errors++;
                report.errorMessages.push_back(wxString::Format(
                    "Строка %d: не удалось обновить '%s'", row.lineNumber,
                    wxString::FromUTF8(row.name)));
            } else {
                report.overwrittenDefaults++;
            }
        } else {
            if (!defaults_.insert(d)) {
                report.errors++;
                report.errorMessages.push_back(wxString::Format(
                    "Строка %d: не удалось создать '%s'", row.lineNumber,
                    wxString::FromUTF8(row.name)));
            } else {
                report.createdDefaults++;
            }
        }
    }

    return true;
}