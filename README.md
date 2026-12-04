# NordLabAI

ИИ-ассистент внутри Archicad 27–30: чат по проекту, каталог команд Archicad, сценарии-палитры,
документы и журнал действий.

![Палитра NordLabAI](docs/app-preview.png)

> Состояние проекта — [`PROJECT_STATE.md`](PROJECT_STATE.md) ·
> состояние сайта каталога — [`docs/site-state.md`](docs/site-state.md) ·
> заметки о выпуске — [`docs/release-notes-1.0.0.md`](docs/release-notes-1.0.0.md)

## Что умеет

- **Чат по проекту** в четырёх режимах: Спросить (только чтение), План (план шагов), Создать
  (разработка сценариев), Агент (выполнение команд). До 50 шагов на ход.
- **Каталог 832 команд Archicad** со схемами входа и выхода, примерами и подписями RU/EN/ES/DE.
- **Сценарии** — повторяемые операции с параметрами и своей палитрой; пробный прогон, таблица,
  выделение, обмен пакетами `.nlscenario`.
- **Документы** — PDF, Excel, Word, PowerPoint, картинки; таблицы в CSV.
- **Журнал и рецепты** — что уже выполнялось, с какими параметрами и чем закончилось.
- **Справка внутри Archicad** — меню «Помощь» с полным руководством и поиском по разделам.
- **Ссылки и пути в чате кликабельны**: URL открывается в браузере, путь — в проводнике.

## Требования

| Что | Зачем |
|---|---|
| Windows 10/11 x64 | плагин собран под Windows |
| Archicad 27, 28, 29 или 30 | своя сборка `.apx` на каждую версию |
| Ключ модели | DeepSeek или другой OpenAI-совместимый провайдер |

## Установка

Готовый установщик: `installer\out\NordLabAI-Setup-1.0.0.exe` (собирается
`tools\build-installer.ps1`). Он показывает, какие версии Archicad 27–30 найдены и на каком они
языке; галочками отметьте версии, для которых ставить плагин, и нажмите «Установить». Мастер
запустится на русском, английском, немецком или испанском; если язык Archicad не поддерживается
или Archicad не найден — на английском. Тихая установка: `NordLabAI-Setup-1.0.0.exe /quiet`
(ставит для всех найденных версий).

Можно ставить и напрямую: `NordLabAI-1.0.0-ru.msi`, `-en.msi`, `-de.msi` или `-es.msi` — например,
для развёртывания через групповые политики. Мастер ставит файлы в `C:\Program Files\NordLabAI\` и
регистрирует плагин в каждой найденной версии Archicad; нужны права администратора. После
установки: Archicad → меню **NordLab AI** → «Настройки» → провайдер, ключ, «Проверить».

Данные пользователя (`%APPDATA%\NordLabAI`, `Документы\NordLabAI`) установщик не трогает.

## Сборка из исходников

Нужны: CMake 3.16+, Visual Studio 2022 (toolsets **v142** и **v143**), Python 3.12, API Development
Kit соответствующей версии Archicad. Всё это ставит один скрипт (PowerShell от имени администратора;
повторный запуск ничего не ломает, `-CheckOnly` только показывает, чего не хватает, `-Installer`
добавляет WiX для MSI):

```powershell
powershell -ExecutionPolicy Bypass -File tools\setup-build-env.ps1
```

```powershell
# каталог команд (в git не хранится, генерируется из документации Tapir)
python tools\fetch_catalog.py --tag 2.1.0

# одна версия (Archicad 27) в plugins\NordLabAI.apx + каталог + лицензии
powershell -ExecutionPolicy Bypass -File tools\build.ps1

# все версии 27–30 в dist\<ver>\NordLabAI-<ver>.apx
powershell -ExecutionPolicy Bypass -File tools\build-all.ps1
powershell -ExecutionPolicy Bypass -File tools\build-all.ps1 -Only 27,28

# установщик
powershell -ExecutionPolicy Bypass -File tools\build-installer.ps1
```

Особенности, которые нельзя терять:

- **v142** для DevKit 27/28, **v143** для 29/30; при смене тулсета кэш сборки удаляется.
- **C++20** для 29/30 (GSRoot), C++17 для 27/28.
- У DevKit 30.3000 нет `CompileResources.py` — берётся из 29 (переменная `AC_RESOURCE_COMPILER`).
- **Ресурсы перекомпилируются принудительно** на каждой сборке: иначе в `.apx` остаётся старое
  меню или старая страница палитры.

## Проверки

```powershell
python tools\test_all.py      # 45 проверок без Archicad
python tools\live_checks.py   # проверки на живом проекте через JSON API Archicad
```

`test_all.py` проверяет артефакты сборки, каталог и подписи, рецепты, сценарии, синтаксис страниц,
node-наборы (`check_scenario_vars.js`, `check_journal.js`, `check_command_labels.js`,
`check_unsafe.js`), отсутствие BOM в поставляемых JSON, лицензионные файлы.

## Структура

```
CMakeLists.txt          сборка add-on
src/                    C++: меню, палитры, мост JS, чат, встроенный движок команд, документы, сценарии, журнал
RFIX/                   HTML-палитры (app, settings, commands, scenario, help), UI-кит, ресурсы
RINT/NordLabAI.grc      меню и описания палитр
catalog/                сгенерированный каталог команд (в git не хранится)
dist/<ver>/             собранные .apx по версиям Archicad
installer/              WiX-проект MSI и скрипт регистрации
tools/                  сборка, каталог, подписи, тесты, упаковка сценариев, установщик
docs/                   знания, спеки, состояние, заметки о выпуске
```

## Данные и папки

| Что | Где |
|---|---|
| Настройки | `%APPDATA%\NordLabAI\settings.json` |
| Рабочие области и журнал | `%APPDATA%\NordLabAI\workspaces.jsonl`, `<область>\.nordlab\` |
| Сценарии, вложения, выгрузки, корзина | `Документы\NordLabAI\` |

## Лицензия

MIT — см. [`LICENSE`](LICENSE). Сторонние компоненты и их уведомления —
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md): Tapir Additional JSON Commands Add-On
(MIT, Enzyme APD), RapidJSON (MIT, Tencent), отдельные условия Archicad API Development Kit.
