#include "utils/HelpManager.h"
#include "utils/Logger.h"
#include <wx/filename.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>

#ifdef __WXMSW__
// Порядок важен: winsock2.h должен идти до windows.h.
// Но для ShellExecuteW winsock не нужен, поэтому подключаем только shellapi.
#include <shellapi.h>
#endif

// ============================================================
//  HelpManager
// ============================================================
wxString HelpManager::helpDir() {
    wxFileName exePath(wxStandardPaths::Get().GetExecutablePath());
    return exePath.GetPath() + wxFILE_SEP_PATH +
           "data" + wxFILE_SEP_PATH +
           "help" + wxFILE_SEP_PATH;
}

void HelpManager::bindF1(wxWindow* form, const wxString& contextName) {
    if (!form) return;

    if (!contextName.IsEmpty()) {
        form->SetName(contextName);
    }

    form->Bind(wxEVT_CHAR_HOOK,
        [form](wxKeyEvent& event) {
            if (event.GetKeyCode() == WXK_F1) {
                wxString context = form->GetName();

                wxWindow* focused = wxWindow::FindFocus();
                wxString anchor;
                if (focused && focused != form) {
                    // Якоря есть только у полей с осмысленным именем field_xxx.
                    // Служебные имена wxWidgets (text, button, panel...) не
                    // превращаем в заведомо несуществующие фрагменты URL.
                    const wxString name = focused->GetName();
                    if (name.StartsWith("field_")) anchor = name;
                }

                HelpManager::showHelp(form, context, anchor);
                return;
            }
            event.Skip();
        });
}

void HelpManager::showHelp(wxWindow* parent,
                           const wxString& context,
                           const wxString& anchor) {
    if (context.IsEmpty()) {
        wxMessageBox("Для этого окна справка не настроена.",
                     "Справка", wxOK | wxICON_INFORMATION, parent);
        return;
    }

    wxString fileName = context;
    if (fileName.Find('.') == wxNOT_FOUND) {
        fileName += ".html";
    }

    wxString path = helpDir() + fileName;

    if (!wxFileName::FileExists(path)) {
        Logger::info("HelpManager: файл справки не найден: " + path.ToStdString());
        wxMessageBox(
            wxString::Format(
                "Файл справки для этого окна ещё не создан.\n\n"
                "Ожидаемый путь:\n%s",
                path),
            "Справка", wxOK | wxICON_INFORMATION, parent);
        return;
    }

    // Формируем URL вида file:///путь/к/файлу.html#anchor
    wxString urlPath = path;
    urlPath.Replace("\\", "/");

    wxString url = "file:///" + urlPath;
    if (!anchor.IsEmpty()) {
        url += "#" + anchor;
    }

    Logger::info("HelpManager: открытие справки: " + url.ToStdString());

#ifdef __WXMSW__
    HINSTANCE result = ShellExecuteW(nullptr, L"open",
                                     url.wc_str(), nullptr, nullptr,
                                     SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        wxMessageBox(
            wxString::Format(
                "Не удалось открыть браузер для справки.\n\n"
                "Вы можете открыть файл вручную:\n%s",
                path),
            "Справка", wxOK | wxICON_WARNING, parent);
    }
#else
    if (!wxLaunchDefaultBrowser(url)) {
        wxMessageBox(
            wxString::Format(
                "Не удалось открыть браузер для справки.\n\n"
                "Вы можете открыть файл вручную:\n%s",
                path),
            "Справка", wxOK | wxICON_WARNING, parent);
    }
#endif
}
