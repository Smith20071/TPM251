#pragma once
#include <wx/event.h>
#include <string>
#include "modbus/DeviceState.h"

// ============================================================
//  События из потоков опроса в UI и результат команды.
//  Объявлены отдельно от менеджера, чтобы их могли включать
//  и ChannelThread, и MainFrame.
// ============================================================
wxDECLARE_EVENT(EVT_DEVICE_STATE,            wxThreadEvent);
wxDECLARE_EVENT(EVT_DEVICE_COMMAND_RESULT,   wxThreadEvent);
wxDECLARE_EVENT(EVT_DEVICE_PROGRAM_FINISHED, wxThreadEvent);
wxDECLARE_EVENT(EVT_DEVICE_ERROR,            wxThreadEvent);

struct CommandResult {
    int         deviceId = 0;
    CommandType type = CommandType::ReadConfig;
    bool        success = false;
    std::string message;
};
