#pragma once
#include <wx/wx.h>
#include <memory>
#include "data/Database.h"
#include "modbus/DeviceManager.h"
#include <wx/snglinst.h>
#include <memory>

class App : public wxApp {
public:
    virtual bool OnInit() override;
    virtual int  OnRun() override;
    virtual int  OnExit() override;

    Database&       db()       { return *db_; }
    DeviceManager&  devices()  { return *devices_; }

private:
    std::unique_ptr<Database>      db_;
    std::unique_ptr<DeviceManager> devices_;
    std::unique_ptr<wxSingleInstanceChecker> instanceChecker_;
    bool helperMode_ = false;
};
