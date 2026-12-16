#pragma once
// ============================================================
//  Общие помощники для импорта/экспорта архивов.
// ============================================================
#include <memory>
#include <string>

#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/stdpaths.h>
#include <wx/string.h>
#include <wx/utils.h>
#include <wx/wfstream.h>
#include <wx/zipstrm.h>

namespace archiveutil {

// Временная папка с распакованным архивом; удаляется в деструкторе.
class TempDir {
public:
    TempDir() = default;
    ~TempDir() { clear(); }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const wxString& path() const { return dir_; }

    // Распаковать ZIP во временную папку. Файлы берутся по короткому имени —
    // подпапки внутри архива и «..» игнорируются.
    bool unpack(const std::string& archivePath, std::string& err) {
        clear();

        dir_ = wxStandardPaths::Get().GetTempDir() + wxFILE_SEP_PATH +
               wxString::Format("heatcontrol_refs_%lu",
                                static_cast<unsigned long>(wxGetProcessId()));
        if (wxFileName::DirExists(dir_))
            wxFileName::Rmdir(dir_, wxPATH_RMDIR_RECURSIVE);
        if (!wxFileName::Mkdir(dir_, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) {
            err = "не удалось создать временную папку";
            dir_.clear();
            return false;
        }

        wxFFileInputStream in(wxString::FromUTF8(archivePath.c_str()));
        if (!in.IsOk()) {
            err = "не удалось открыть архив";
            clear();
            return false;
        }

        wxZipInputStream zip(in);
        int count = 0;

        while (true) {
            std::unique_ptr<wxZipEntry> entry(zip.GetNextEntry());
            if (!entry) break;
            if (entry->IsDir()) continue;

            const wxString base = wxFileName(entry->GetName()).GetFullName();
            if (base.IsEmpty()) continue;

            wxFFile f(dir_ + wxFILE_SEP_PATH + base, "wb");
            if (!f.IsOpened()) {
                err = "не удалось записать " + base.utf8_string();
                clear();
                return false;
            }

            char buf[8192];
            while (true) {
                const size_t n = zip.Read(buf, sizeof(buf)).LastRead();
                if (n == 0) break;
                if (f.Write(buf, n) != n) {
                    err = "ошибка записи " + base.utf8_string();
                    clear();
                    return false;
                }
            }
            f.Close();
            ++count;
        }

        if (count == 0) {
            err = "архив пустой";
            clear();
            return false;
        }
        return true;
    }

    void clear() {
        if (!dir_.IsEmpty() && wxFileName::DirExists(dir_))
            wxFileName::Rmdir(dir_, wxPATH_RMDIR_RECURSIVE);
        dir_.clear();
    }

private:
    wxString dir_;
};

} // namespace archiveutil
