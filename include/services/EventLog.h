#pragma once
#include <string>
#include <vector>
#include <wx/string.h>
#include "data/Models.h"

class Database;

class EventLog {
public:
    static void init(Database* db);
    static void setUser(const User& u);

    static void write(const wxString& event, const wxString& details = "");
    static void write(const wxString& event, const wxString& details, int device_id);

    static bool list(int limit, std::vector<LogEntry>& out);
    static const std::string& lastError() { return last_error_; }

    static void diff(const wxString& field, const std::string& oldV, const std::string& newV, wxString& changes);
    static void diff(const wxString& field, int oldV, int newV, wxString& changes);
    static void diff(const wxString& field, double oldV, double newV, wxString& changes);
    static void diff(const wxString& field, bool oldV, bool newV, wxString& changes);
    static void diffSteps(const std::vector<Step>& oldSteps, const std::vector<Step>& newSteps, wxString& changes);
    static wxString stepsToString(const std::vector<Step>& steps);

private:
    static void writeImpl(const wxString& event, const wxString& details,
                          int device_id, bool bindDevice);

    static Database*   db_;
    static int         user_id_;
    static std::string user_name_;
    static std::string last_error_;
};