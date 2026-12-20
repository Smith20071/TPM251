#pragma once
#include "modbus/DeviceState.h"

// ============================================================
//  Классификация переходов режима прибора по результатам опроса.
//
//  ТРМ251 не сообщает, откуда пришла команда пуска/останова. Поэтому
//  команда с панели прибора распознаётся по переходу режима:
//    0/3 (Стоп/Завершено) -> 1 (Работа)  — внешний запуск;
//    1 (Работа) -> 0 (Стоп)              — внешняя остановка.
//  Переход 1 -> 3 — штатное завершение программы, его обрабатывает
//  ChannelThread отдельно (ProgramStopped + сигнал).
//
//  Чтобы не задвоить команды, отправленные из HeatControl, после успешного
//  Start/Stop ChannelThread сообщает об этом трекеру. Ожидаемый режим
//  поглощается без события. Если прибор несколько опросов подряд ещё
//  показывает прежний (или промежуточный) режим, ожидание истекает, чтобы
//  последующие настоящие внешние команды снова были видны в журнале.
// ============================================================
enum class DeviceModeChange {
    None,
    ExternalStart,
    ExternalStop
};

class DeviceModeTracker {
public:
    // Сколько опросов с режимом, отличным от ожидаемого, ещё считаем
    // задержкой отклика прибора после нашей команды.
    static constexpr int kOwnCommandStaleLimit = 3;

    // Первый успешный опрос только запоминает исходный режим: программу
    // могли запустить до включения HeatControl, это не внешняя команда.
    DeviceModeChange observePoll(int mode, int program);

    // Вызывать только после успешного подтверждения нашей Start/Stop.
    void noteOwnCommandSucceeded(CommandType type, int slot);

    void reset();

private:
    struct PendingOwnCommand {
        bool        active = false;
        CommandType type = CommandType::Start;
        int         targetMode = 0;
        int         slot = 0;
        int         nonTargetPolls = 0;
    };

    bool              initialized_ = false;
    int               lastMode_ = 0;
    int               lastProgram_ = 0;
    PendingOwnCommand pending_;
};
