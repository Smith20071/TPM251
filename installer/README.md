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
    /DAppVersion=0.4.43 installer\HeatControl.iss
```

Версию обычно передаёт `make_release.py` из `include/Version.h`.

## README и логин с паролем

Первая страница установщика — `InfoBeforeFile` с тем же файлом
`READ_ME.txt`, который копируется в папку программы. В начале памятки
указаны имя пользователя (логин) `admin`, пароль `admin` и порядок смены
пароля администратора. На странице завершения установки по умолчанию
отмечен флажок «Открыть README (логин и пароль для первого входа)»
(флаг `isreadme` у файла в `[Files]`): памятка открывается связанной с
`.txt` программой. Флажок можно снять — `READ_ME.txt` остаётся в папке
программы.

`installer/READ_ME.txt` — единый источник памятки: его же берёт
`tools/make_release.py` для портативного установочного ZIP и для
установщика. Файл хранится в UTF-8 с BOM, переводы строк CRLF; Inno Setup
6 читает такой текст на странице `InfoBeforeFile`.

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
