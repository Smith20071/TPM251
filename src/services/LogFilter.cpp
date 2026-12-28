#include "services/LogFilter.h"

#ifdef __WXMSW__
#include <windows.h>
#endif

namespace {

wxString lowerCase(const wxString& text) {
#ifdef __WXMSW__
    if (!text.IsEmpty()) {
        const std::wstring src = text.ToStdWstring();
        std::wstring dst(src.size(), L'\0');
        const int n = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE,
                                    src.data(), static_cast<int>(src.size()),
                                    &dst[0], static_cast<int>(dst.size()),
                                    nullptr, nullptr, 0);
        if (n > 0) return wxString(dst.data(), static_cast<size_t>(n));
    }
#endif
    return text.Lower();
}

bool containsSubstring(const std::string& value, const wxString& lowerSearch) {
    if (value.empty()) return false;
    return lowerCase(wxString::FromUTF8(value)).Contains(lowerSearch);
}

} // namespace

bool matchesLogFilter(const LogEntry& entry, const LogFilter& filter) {
    if (filter.device_id != -1 && entry.device_id != filter.device_id)
        return false;
    if (filter.event_id != 0 && entry.event_id != filter.event_id)
        return false;
    if (filter.pid_only && !isPidLogEvent(entry.event_id))
        return false;
    if (filter.operator_id != -1 && entry.operator_id != filter.operator_id)
        return false;

    if (filter.hasPeriod) {
        const wxString createdAt = wxString::FromUTF8(entry.created_at);
        if (!filter.from.IsEmpty() && createdAt < filter.from) return false;
        if (!filter.to.IsEmpty() && createdAt > filter.to) return false;
    }

    if (!filter.search.IsEmpty()) {
        const wxString search = lowerCase(filter.search);
        if (!containsSubstring(entry.created_at, search) &&
            !containsSubstring(entry.event_name, search) &&
            !containsSubstring(entry.operator_name, search) &&
            !containsSubstring(entry.device_name, search) &&
            !containsSubstring(entry.details, search))
            return false;
    }
    return true;
}

bool isPidLogEvent(int eventId) {
    return eventId >= 71 && eventId <= 74;
}

namespace {
wxString tsvCell(const std::string& value) {
    wxString s = wxString::FromUTF8(value.c_str());
    s.Replace("\r", " ");
    s.Replace("\n", " ");
    s.Replace("\t", " ");
    return s;
}
} // namespace

wxString buildLogTsv(const std::vector<LogEntry>& entries) {
    wxString out = "Время\tУстройство\tСобытие\tОператор\tПодробности\r\n";
    for (const auto& e : entries) {
        out += tsvCell(e.created_at);    out += "\t";
        out += tsvCell(e.device_name);   out += "\t";
        out += tsvCell(e.event_name);    out += "\t";
        out += tsvCell(e.operator_name); out += "\t";
        out += tsvCell(e.details);       out += "\r\n";
    }
    return out;
}
