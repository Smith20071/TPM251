# HeatControl — точка входа для новой сессии

Актуально на **18.12.2026 23:19** (Asia/Yekaterinburg).
Проект: `F:\Project\_Electronics\TPM251\V10`. Версия: **0.4.14**
(`include/Version.h`). Полное описание — `README.md`.

**Правило сессий:** работаем в сессиях не дольше 1 дня (часто пересоздаём
раньше). Новая сессия начинает с чтения этого файла, а не всего проекта.
После значимой работы и в конце сессии файл нужно обновить: дата, версия,
HEAD, состояние `git status`, релиз, что сделано / что дальше.

## Состояние на 18.12.2026 23:19

- Ветка `main`, remote `origin` = https://github.com/Smith20071/TPM251.git.
- Коммит 0.4.14 — `321866b` («Версия 0.4.14: предупреждение о конфликте
  адресов ТРМ251»); он отправлен в `origin/main` 18.12.2026. После него мог
  появиться служебный коммит обновления этого файла — актуальный HEAD смотреть
  в `git log -1`. Предыдущий коммит — `42b8a5e` (0.4.13).
- В коммит `321866b` вошли: `AI_CONTEXT.md`, `README.md`,
  `build/HeatControl.exe`, `build/data/help/devices.html`, `include/Version.h`,
  `include/services/DeviceAddress.h`, `include/ui/DeviceDialog.h`,
  `installer/HeatControl.iss`, `installer/README.md`,
  `src/services/DeviceAddress.cpp`, `src/ui/DeviceDialog.cpp`,
  `tools/release_notes/0.4.14.txt`.
- Рабочее дерево после push чистое; единственный untracked —
  `build/data/Телеметрия_2026-12-16.csv` (пользовательский экспорт).
- **Не коммитить:** `build/data/Телеметрия_2026-12-16.csv` — пользовательский
  экспорт (untracked). `scratch/` и `release/` в git не входят.
- `AI_CONTEXT.md` теперь tracked; при следующих изменениях обновлять его
  и коммитить вместе с работой (по явной просьбе пользователя).
- `release/0.4.14/` собран локально: `HeatControl.exe`, `help.zip`,
  `resources.zip`, `update.json`; рядом `release/HeatControl-0.4.14.zip`
  (10 615 745 байт) и `release/HeatControl_Setup_0.4.14.exe` (9 718 012 байт).
  На Яндекс.Диск ничего не загружалось (скрипт загрузку не делает).
- `F:\HT` — установленная рабочая копия **0.4.13**, процесс был запущен;
  её не трогали. `V9` — резервная исходная копия, не трогать.
- `tests/` пуст; проверки лежат в `scratch/` (песочница ~1 ГБ, в git не
  входит, не читать целиком). `docs/HANDOFF_V8.md` устарел.
- В дереве README в `TPM251/V9/` — старая подпись каталога, это не ошибка
  сборки.

## Последняя задача — 0.4.14, контроль адресов ТРМ251

Запрос пользователя: по инструкции ТРМ251 (п. 7.10.2) прибор с базовым
адресом `Addr` занимает 8 адресов `Addr…Addr+7`; на одной линии базовые
адреса должны быть с шагом 8 (16, 24, 32…), адрес 2040 — широковещательный.
Нужно предупреждать о пересечении диапазонов, **не запрещая** сохранить адрес.

Реализовано:

- `include/services/DeviceAddress.h`, `src/services/DeviceAddress.cpp`:
  `tpm251addr::rangesOverlap()`; `findAddressConflicts(devices, selfId,
  connectionId, addr)`; `formatAddressConflictWarning(...)` — текст для формы
  с диапазонами, именем конфликтующей печи, правилом шага 8 и п. 7.10.2;
  `formatAllAddressConflicts(...)` — сводка для списка; `addressRuleHint()`.
- Конфликт = пересечение `[addr..addr+7]` с другим прибором на **том же**
  `connection_id` (только `connection_id > 0`). Учитываются все печи на этом
  интерфейсе независимо от `enable`/`service` (выключенная в настройках печь
  тоже занимает адрес). Разные интерфейсы не сравниваются; печь без
  интерфейса не участвует. Разные TCP-шлюзы на одну физическую линию
  программа различить не может.
- `src/ui/DeviceDialog.cpp`, `EditDeviceDialog`: красное жирное предупреждение
  под полями, пересчитывается сразу при вводе адреса и смене интерфейса;
  высокое окно подрастает по высоте, текст переносится по ширине.
  В `onOk` при конфликте — `wxMessageBox` «Всё равно сохранить этот адрес?»
  (`wxYES_NO | wxNO_DEFAULT`); при «Да» адрес сохраняется.
- `DeviceDialog`: у конфликтующих строк адрес вида `16 (!)` и красный цвет
  (даже если печь выключена); под списком красная жирная сводка с именами,
  адресами и правилом; без конфликтов — серая подсказка о правиле. Сводка
  обновляется после сохранения/сортировки, переносится по ширине окна.
- `README.md`, `build/data/help/devices.html`, `tools/release_notes/0.4.14.txt`
  обновлены; версия поднята в `include/Version.h`, fallback в
  `installer/HeatControl.iss` (UTF-8 BOM сохранён), пример в
  `installer/README.md`. `build/HeatControl.exe` пересобран.
- Импорт настроек (`SettingsImporter`) отдельного предупреждения об адресах
  не показывает; после импорта конфликты видны в окне «Устройства».

### Проверки 0.4.14 (фактические результаты)

- `& scratch\run_device_address_tests.ps1` — **59 OK, FAIL=0**.
  Исходник `scratch/test_device_address.cpp`; линкуется с
  `build/src/services/DeviceAddress.o`.
- `scratch/ui_probe.cpp` + `scratch/build_ui_probe.ps1`: автоматический
  UI-пробник на временной `scratch/ui_probe.db`; открывает настоящие
  `DeviceDialog`/`EditDeviceDialog` (через `CallAfter`), читает элементы,
  меняет адрес 18→24→23→16→17, проверяет появление/исчезновение
  предупреждения, нажимает OK и подтверждает «Да» (клик из фонового потока
  через Win32 `FindWindowW`/`BM_CLICK`). Результат — **38 OK, FAIL=0**;
  адрес 17 с конфликтом реально сохранился в БД. Отчёт:
  `scratch/ui_probe_report.txt`, снимки `scratch/ui_devices.png`,
  `scratch/ui_edit_conflict.png`, `scratch/ui_edit_free.png`
  (`PrintWindow` с флагом 0; флаг 2 даёт чёрный снимок).
- `& scratch\run_update_tests.ps1` — все прошли:
  `test_update_core` 83 OK, `test_update_dialog` 21 OK,
  `test_update_settings` 27 OK, `test_seed` (26 материалов, 9 режимов,
  5 сред, 85 шаблонов, 94 шага, 55 карт, 168 точек, 6 зон),
  `test_log_filter` 12 OK, `test_template_update` 12 OK.
- Сборка `mingw32-make` — exit 0; `tools/make_release.py` — exit 0,
  изменений 5, SHA-256 exe и архивов — см. `release/0.4.14/update.json`.
- `scratch/ui_probe.exe`, `.db`, `.txt` — временные артефакты, не результат.

## Что это

Настольная программа Windows для управления муфельными печами с приборами
ОВЕН ТРМ251 (или совместимыми). Стек: C++17, wxWidgets 3.2 (статическая
сборка), SQLite (встроена в `third_party`), wxPdfDoc (PDF), nlohmann/json.

Умеет: справочники (материалы, режимы, среды, шаблоны рецептов, шаблоны
тех. карт, точки отпуска, запрещённые зоны), рецепты и технологические карты,
связь с печами по Modbus TCP и RTU, загрузку/пуск/стоп программ, журнал
событий, телеметрию с графиком, печать и PDF, импорт/экспорт CSV, онлайн-
обновления, установщик.

## Сборка, тесты, релиз

- `cmd /c "cd /d F:\Project\_Electronics\TPM251\V10 && C:\msys64\mingw64\bin\mingw32-make.exe > scratch\build.log 2>&1"`
  (именно `mingw32-make`, не `make`: Makefile зовёт CMD). Результат —
  `build/HeatControl.exe`. `mingw32-make clean` не трогает `build/data`.
- Тулчейн: MinGW-w64 `g++`/`windres` (`C:\msys64\mingw64\bin`),
  wxWidgets 3.2 в `C:\wxWidgets` (`lib\gcc_lib`).
- Python: `C:\Espressif\tools\python\python.exe`. Релиз:
  `& 'C:\Espressif\tools\python\python.exe' tools\make_release.py`
  (пишет в `release/<версия>/`, `release/HeatControl-<версия>.zip`,
  `release/HeatControl_Setup_<версия>.exe`; Inno Setup 6.7.3 в
  `%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe`). Заметки берутся из
  `tools/release_notes/<версия>.txt`; в `release/` в git не коммитить.
- **SQLite только с `-DSQLITE_THREADSAFE=1`** (так в Makefile): база пишется
  из UI и из потока канала; при 0 — повреждение страниц БД.
- Кодировки: исходники UTF-8 → строки в exe CP1251. Сравнивать строки из БД
  с литералами только через `wxString`; не склеивать UTF-8-литералы с
  `std::string`; символы вне CP1251 ломают компиляцию. HTML справки — UTF-8.
  В новых проверках использовались `…`, `–`, `—`, `«»`, `•` — сборка прошла.
- Данные: `build/data/{help, sounds, seed, heatcontrol.db, heatcontrol.log}`.
  `build/data/help` и `build/data/seed` — в git, остальное игнорируется.
- Новая версия: поднять в `include/Version.h`; обновить fallback `AppVersion`
  в `installer/HeatControl.iss` (сохранять UTF-8 BOM: `EF BB BF`), пример в
  `installer/README.md`, `tools/release_notes/<версия>.txt`, статус в
  `README.md` и при необходимости справку; затем сборка, тесты, релиз.
- Staging (когда попросят коммит): `git add -A`, затем
  `git reset -q -- "build/data"`, затем
  `git add -- "build/data/help" "build/data/seed"`.
  `AI_CONTEXT.md` при необходимости исключить отдельно.
- Сообщение коммита писать через `write` без BOM: тема, пустая строка,
  пункты `-`. Коммит и push — только по явной просьбе.

## Слои и где что лежит

| Слой | Файлы | Ответственность |
|---|---|---|
| `app/` | `App.cpp`, `App.h` | wxApp: БД, DeviceManager, один экземпляр, helper-режим обновления |
| `ui/` | `MainFrame`, `DashboardPanel`, `DeviceTile`, ~40 диалогов | окно, плитки печей, все формы, события DeviceEvents |
| `modbus/` | `IModbusClient`, `ModbusTcpClient`, `ModbusRtuClient`, `ChannelThread`, `DeviceManager`, `DeviceState`, `DeviceEvents` | транспорт, опрос, команды, события в UI |
| `data/` | `Database`, репозитории | схема, миграции, CRUD |
| `services/` | `EventLog`, `TelemetryLog`, `CsvUtil`/`CsvWrite`, `ReferenceImporter/Exporter`, `Recipe*`, `Route*`, `Settings*`, `SeedData`, `DeviceAddress`, `PrintForms`, `Update*`, `YandexDisk`, `LogFilter`, `ArchiveUtil` | журнал, телеметрия, CSV, импорт/экспорт, печать, обновления |
| `utils/` | `HelpManager`, `Logger`, `Sha256`, `NotesMarkup`, `WindowState` | справка, лог, хэш, разметка примечаний, окно |
| `tools/` | `make_release.py`, `build_refs.py`, `collect_bundle.py`, `dir.py` | релиз и сборка справочников |

`include/` и `src/` зеркальны. Объектники — в `build/src`, `build/third_party`.

## Связь (Modbus)

- **Владелец ресурса — канал связи** (`Connection`), а не печь: COM-порт нельзя
  открыть дважды, на линии RS485 несколько приборов. `ChannelThread` — поток
  на канал, опрашивает свои приборы по кругу, меняя адрес (`setUnitId`).
- `DeviceManager` — фасад: `configure(connections, devices, pollIntervalSec)`,
  `sendCommand`, `getState`, `connectedCount`.
- Команды (`CommandType`): `LoadProgram`, `Start`, `Stop`, `ReadConfig`.
  Загрузка и пуск разрешены в режимах «Стоп» (0) и «Завершено» (3).
  `Start` пишет номер программы в `0x000F`, затем катушку `0x0050`.
- `DeviceState` (снимок для UI): `temperature`, `setpoint`, `program`, `step`,
  `mode`, `output`, `error`, `connected`, `activeSteps`, `slotSteps[3]`.
- События (`DeviceEvents.h`): `EVT_DEVICE_STATE`, `EVT_DEVICE_COMMAND_RESULT`,
  `EVT_DEVICE_PROGRAM_FINISHED`, `EVT_DEVICE_ERROR`.
- Регистры: состояние `0x0003..0x0011`; программы `0x0101`, `0x0115`, `0x0129`
  (по 20 регистров: 5 шагов × 4); выбор программы `0x000F`; пуск/стоп — катушка
  `0x0050`.
- Режимы прибора: 0 Стоп, 1 Работа, 2 Критическая авария, 3 Программа
  завершена. Завершение — `1→3`; `1→0` считается остановкой, тревоги нет.
- Адресация ТРМ251: базовый адрес занимает `Addr..Addr+7`; на одной линии
  базовые адреса с шагом 8 (`16, 24, 32…`). Пересечение диапазонов —
  предупреждение, не запрет (`services/DeviceAddress.*`, см. выше).
  `addr` в модели — это базовый адрес; проверка только в пределах одного
  `connection_id`.
- Каналы настраиваются в «Настройки → Интерфейсы связи» (TCP: host/port;
  RTU: COM-порт, baud, формат кадра, timeout). Печи — в «Настройки → Устройства».
- Историческая диагностика: раньше канал 1 — TCP 192.168.5.114:502, timeout
  2000 мс, печи 16 и 18; эмулятор обслуживал только unit 16. Таймаут при
  19200 бод не проблема (~30–35 мс на 20 регистров). Если печь включена в
  опросе (`enable && service`), её ошибки могут рвать общий сокет канала;
  при `service=0` канал её не опрашивает. Сейчас в локальной базе V10:
  печь 1 — 16 (conn 1, enable), печь 3 — 18 (conn 1, enable=0), печь 2 — 16
  и печь 4 — 18 на conn 2 (интерфейс выключен); 16/18 — конфликт, для
  второго прибора на линии правильно 24.

## Модель данных (`include/data/Models.h`)

- `Material` — марка: `name`, `gost`, `group_name`, `hidden`, `notes`.
- `Mode` — режим (операция): `name`, `extra_tab`, `hidden`, `notes`.
- `Cooling` — среда охлаждения.
- `Part` (рецепт = операция с фиксированными временами): `material_id`,
  `mode_id`, `cooling_id`, `thickness`, `hidden`, `steps[]`.
- `Step`: `number` 1..5, `temp` (°C), `rate_min`, `hold_min` (мин).
- `Default` (шаблон рецепта, формула времени): `name`, `material_id`,
  `mode_id`, `cooling_id`, `hard_min/max`, `hard_sign`, `notes`,
  `steps[]` — `DefaultStep`: `temp`, `min_rate`, `coeff_rate`,
  `min_hold`, `coeff_hold`.
- `DefaultRoute` (шаблон тех. карты): `name`, `material_id`, `hard_min/max`,
  `op1_id..op3_id` (ссылки на `defaults`), `purpose`, `notes`.
- `Route` (фактическая тех. карта): `name`, `material_id`, `hard_target`,
  `thickness`, `mode1_id..mode3_id` (скелет операций), `part1_id..part3_id`
  (рецепты операций), `notes`.
- `CurvePoint` — точка отпуска: `material_id`, `mode_id`, `temp`, `hardness`,
  `hard_min/max`, `hold_h`, `section_mm`, `quench`, `src`, `src_name`, `status`.
- `Exclusion` — запрещённая зона: `material_id`, `mode_id`, `temp_from/to`,
  `kind`, `warning`, `trust`, `source`.
- `Connection` — канал: `kind` (0 TCP, 1 RTU), `host`, `port`, `com_port`,
  `baud`, `data_bits`, `parity`, `stop_bits`, `timeout_ms`, `enable`.
- `Device` — печь, `id` 1..8: `name`, `addr` (базовый Modbus), `connection_id`,
  `enable`, `service`, `recovery_sec`, `last_part_id`.
- `AppSettings` — одна запись: `poll_interval_sec` (5), `confirm_start`, звук,
  трей, история, обновления, размеры окна.
- `LogEntry` — журнал; `TelemetryPoint` — `device_id`, `created_at`, `temp`,
  `setpoint`, `output`.

Таблицы БД (`Database.cpp`): `event_types`, `users`, `materials`, `modes`,
`cooling`, `parts`, `steps`, `defaults`, `default_steps`, `curves`,
`exclusions`, `default_routes`, `routes`, `connections`, `devices`,
`app_settings`, `window_sizes`, `log`, `telemetry`.

## Ключевые правила предметной области

- Время шага шаблона: `max(минимум, коэффициент × толщина)`. Пересчёт — при
  нажатии «Загрузить из справочника» на вкладке рецепта; далее значения
  фиксируются в рецепте и правятся вручную.
- В приборе 3 программы × 5 шагов. Один рецепт = одна программа = один слот.
  Тех. карта = до 3 операций, каждая — отдельный рецепт/слот.
- Телеметрия пишется при каждом успешном опросе: время, температура, уставка,
  выходная мощность (`telemetry`).
- Журнал событий append-only: фильтры по печи/событию/оператору, поиск по
  подстроке, период; правки пишутся с диффом «было -> стало».
- Закрытие окна по умолчанию сворачивает в трей: опрос и запись телеметрии
  продолжаются. Приложение однопоточное в части UI, потоки — по каналам связи.
- Закрытие «Интерфейсов связи», «Устройств», «Общих параметров» без изменений
  не перезапускает опрос (0.4.11).

## Что не сделано (по README, «Статус и что осталось»)

1. **Тесты** — `tests/` пуст; консольные проверки из `scratch/` можно оформить.
2. **Имена сценариев на плитке** — нужна запись при загрузке
   `(device_id, slot, part_id/route_id, шаги)` и сверка с прочитанными из прибора.
3. **Журнал внешних команд** — старт/стоп с панели прибора в журнал не пишутся
   (плитка видит смену режима, журнал — нет).
4. **Фактическая твёрдость** — отложена заказчиком.
5. **F1 во всех диалогах** — подключена не везде.
6. Мелочи: `DefaultDialog` у оператора без шагов; статус точки отпуска не
   показывается; `CurveDialog` не строит график.

## Подводные камни

- `build/HeatControl.exe` лежит в git и меняется при каждой сборке.
- Не путать «шаг рецепта» (точка программы ТРМ251) с «операцией» (рецепт)
  и с «шагом карты» (операция-рецепт).
- `SQLITE_THREADSAFE=1` обязателен, иначе БД повреждается.
- Кодировки: UTF-8 исходники / CP1251 строки в exe; символы вне CP1251
  (`≈`, `→`) ломают компиляцию. Для текста предупреждений используйте
  `wxT("…")`/`wxString` и проверяйте сборкой.
- В `MainFrame` много обработчиков событий обновления информации — искать по
  `EVT_DEVICE_*`, `OnDevice...`.
- В `EditDeviceDialog` поля «Интерфейс» и «Адрес» заблокированы, пока устройство
  включено (`enable`); предупреждение при этом всё равно показывается.
- После изменения `DeviceAddress.cpp` не забыть пересобрать и exe, и объект
  перед запуском `run_device_address_tests.ps1` (он линкует
  `build/src/services/DeviceAddress.o`).
- `ui_probe` использует временную `scratch/ui_probe.db`; перед повторным
  запуском её нужно удалить. `PrintWindow(...,2)` даёт чёрный снимок,
  флаг 0 — нормальный.
- В рабочей папке процесса HeatControl из `F:\HT` может быть запущен
  (`HeatControl.exe` в `F:\HT`), новый exe проверялся отдельно, не подменяя
  установленную копию.

## Как работать с проектом (для новой сессии)

- Сначала прочитать этот файл; затем `git status` и только файлы по задаче.
- Задача формулируется так: **что сделать, какие файлы, ограничения, критерий
  приёмки**. Полное сканирование проекта не нужно.
- Отвечать по-русски, кратко. Отчёт: что изменено и результат проверок.
- Новую тему — новая сессия; в конце обновить этот файл.
- Коммит и push — только по явной просьбе. Без просьбы не менять `F:\HT`,
  `V9` и пользовательский экспорт.
- Крупную работу делить на этапы.
- Справочники: см. `README.md` разделы «Как устроена работа с режимами»,
  «Загрузка справочников», «Телеметрия и журнал», «Архитектура и полезные
  места в коде».
