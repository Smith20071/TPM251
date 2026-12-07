#include "utils/Logger.h"
#include <wx/datetime.h>

std::ofstream Logger::file_;
std::mutex    Logger::mutex_;

void Logger::init(const std::string& path) {
    std::lock_guard<std::mutex> lock(mutex_);
    // Открываем в бинарном режиме, чтобы точно контролировать байты
    file_.open(path, std::ios::out | std::ios::app | std::ios::binary);
    if (!file_.is_open()) return;

    // Если файл пустой — пишем BOM UTF-8 (EF BB BF),
    // чтобы блокнот/PowerShell сразу понимали кодировку
    file_.seekp(0, std::ios::end);
    if (file_.tellp() == 0) {
        const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
        file_.write(reinterpret_cast<const char*>(bom), 3);
    }
    file_.flush();
}

void Logger::write(const wxString& level, const wxString& msg) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!file_.is_open()) return;

    wxDateTime now = wxDateTime::Now();
    wxString line = now.Format("%Y-%m-%d %H:%M:%S")
                  + " [" + level + "] " + msg + "\n";

    // В файл — всегда UTF-8, независимо от локали и кодировки исходников
    std::string utf8 = line.utf8_string();
    file_.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));
    file_.flush();
}

void Logger::info(const wxString& msg)  { write("INFO",  msg); }
void Logger::error(const wxString& msg) { write("ERROR", msg); }

void Logger::close() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (file_.is_open()) file_.close();
}