# Установщик HeatControl

Установщик собирается Inno Setup 6 из скрипта `HeatControl.iss`.
Он не компилирует приложение: берёт готовые `build/HeatControl.exe` и
`build/data/help`, `build/data/sounds`, `build/data/seed`.

## Автоматическая сборка

```powershell
python tools/make_release.py
```

Скрипт ищет `ISCC.exe` в `PATH`, `%LOCALAPPDATA%\Programs\Inno Setup 6` и
типовых местах установки Inno Setup. Можно указать путь явно:

```powershell
python tools/make_release.py --iscc "C:\Program Files (x86)\Inno Setup 6\ISCC.exe"
```

Результат: `release/HeatControl_Setup_<версия>.exe`. Если Inno Setup не
установлен, остальные файлы релиза собираются, а установщик пропускается.
Флаг `--no-setup` отключает сборку установщика явно.

## Ручная сборка

```powershell
& "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe" `
    /DAppVersion=0.4.22 installer\HeatControl.iss
```

Версию обычно передаёт `make_release.py` из `include/Version.h`.

## Что устанавливается

- `HeatControl.exe` и `READ_ME.txt`;
- `data/help`, `data/sounds`, `data/seed`.

База данных в установщик не входит: при первом запуске она создаётся сама и
заполняется справочниками из `data/seed`. Установка идёт в
выбранную пользователем папку; по умолчанию предлагается `C:\hc` (страница
выбора папки не отключается). Для установки запрашиваются права
администратора, а папке программы назначается право изменения для группы
«Пользователи» (`Permissions: users-modify`), чтобы встроенное обновление
могло заменить exe и ресурсы без отдельного запроса UAC. Создаются ярлыки на
рабочем столе и в меню «Пуск», а также штатный деинсталлятор.

Если HeatControl уже запущен, установщик попросит сначала закрыть его
(проверка по мьютексу `AppMutex=HeatControl`).
