#include "services/ExclusionWarnings.h"

namespace exclusion_warnings {

wxString formatForTemperature(const std::vector<Exclusion>& zones, int temp) {
    wxString result;
    for (const auto& z : zones) {
        if (temp < z.temp_from || temp > z.temp_to) continue;

        wxString kind = wxString::FromUTF8(z.kind.c_str());
        kind.Trim(true).Trim(false);
        if (kind.IsEmpty()) kind = "Предупреждение";

        wxString text = wxString::FromUTF8(z.warning.c_str());
        text.Trim(true).Trim(false);

        if (!result.IsEmpty()) result += "\n";
        result += wxString::Format("%s (%d–%d °C): %s",
                                   kind, z.temp_from, z.temp_to, text);
    }
    return result;
}

NoteAppendResult appendToNote(const wxString& notes,
                              const wxString& formattedWarnings) {
    NoteAppendResult result;
    result.notes = notes;

    wxString warnings = formattedWarnings;
    warnings.Trim(true).Trim(false);
    if (warnings.IsEmpty()) return result;

    // Сравниваем с нормализованными переводами строк: NotesField/HTML может
    // хранить CRLF, а сервис формирует LF.
    wxString normalizedNotes = notes;
    normalizedNotes.Replace("\r\n", "\n");
    wxString normalizedWarnings = warnings;
    normalizedWarnings.Replace("\r\n", "\n");
    if (normalizedNotes.Contains(normalizedWarnings)) return result;

    if (!result.notes.IsEmpty()) result.notes += "\n\n";
    result.notes += "Предупреждение оператору:\n" + normalizedWarnings;
    result.added = true;
    return result;
}

} // namespace exclusion_warnings
