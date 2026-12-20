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
wxDECLARE_EVENT(EVT_DEVICE_EXTERNAL_COMMAND, wxThreadEvent);

struct CommandResult {
    int         deviceId = 0;
    CommandType type = CommandType::ReadConfig;
    int         slot = 0;
    int         startStep = 1;
    bool        success = false;
    std::string message;
};

// Пуск/остановка, распознанные по смене режима прибора: команда пришла
// не из HeatControl (например, оператор нажал кнопку на панели ТРМ251).
struct ExternalCommandInfo {
    int         deviceId = 0;
    CommandType type = CommandType::ReadConfig;
    int         program = 0;
};
