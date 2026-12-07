#pragma once
#include <string>
#include <fstream>
#include <mutex>
#include <wx/string.h>

class Logger {
public:
    static void init(const std::string& path);
    static void info(const wxString& msg);
    static void error(const wxString& msg);
    static void close();

private:
    static void write(const wxString& level, const wxString& msg);
    static std::ofstream file_;
    static std::mutex  mutex_;
};
