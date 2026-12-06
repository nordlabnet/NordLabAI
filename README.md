# NordLabAI

ИИ-ассистент внутри Archicad 27–30: чат по проекту, каталог команд Archicad, сценарии-палитры,
документы и журнал действий.

![Палитра NordLabAI](docs/app-preview.png)

> Состояние проекта — [`PROJECT_STATE.md`](PROJECT_STATE.md) ·
> состояние сайта каталога — [`docs/site-state.md`](docs/site-state.md) ·
> заметки о выпуске — [`docs/release-notes-1.2.0.md`](docs/release-notes-1.2.0.md)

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
- **Работа из Claude и других программ с ИИ** — без ключа API: Claude Desktop по подписке, Claude
  Code, Cursor, VS Code, Windsurf, LM Studio подключаются к открытому проекту через MCP-сервер
  NordLab (см. ниже).

## Требования

| Что | Зачем |
|---|---|
| Windows 10/11 x64 | плагин собран под Windows |
| Archicad 27, 28, 29 или 30 | своя сборка `.apx` на каждую версию |
| ИИ — одно из двух | ключ OpenAI-совместимого провайдера (DeepSeek и др.) для чата в палитре **или** программа с MCP: Claude Desktop (подписка Claude), Claude Code, Cursor, VS Code, LM Studio… |
| Node.js 22+ LTS | только для MCP-программ, кроме Claude Desktop (у него свой Node) |

## Установка

Готовый установщик: `installer\out\NordLabAI-Setup-<версия>.exe` (собирается
`tools\build-installer.ps1`). Он показывает, какие версии Archicad 27–30 найдены и на каком они
языке; галочками отметьте версии, для которых ставить плагин, и нажмите «Установить». Мастер
запустится на русском, английском, немецком или испанском; если язык Archicad не поддерживается
или Archicad не найден — на английском. Тихая установка: `NordLabAI-Setup-<версия>.exe /quiet`
(ставит для всех найденных версий).

Можно ставить и напрямую: `NordLabAI-<версия>-ru.msi`, `-en.msi`, `-de.msi` или `-es.msi` — например,
для развёртывания через групповые политики. Мастер ставит файлы в `C:\Program Files\NordLabAI\` и
регистрирует плагин в каждой найденной версии Archicad; нужны права администратора. После
установки: Archicad → меню **NordLab** → «Настройки» → **«Где работает ИИ»**.

Windows может показать предупреждение «Неизвестный издатель»: установщик пока не подписан
сертификатом. Нажмите «Подробнее» → «Выполнить в любом случае».

## Где работает ИИ

В Настройках четыре варианта:

| Вариант | Что происходит |
|---|---|
| **Claude по подписке** | кнопка «Подключить к Claude» открывает расширение NordLab в Claude Desktop, там нажать «Установить»; дальше пишете в **новом** чате Claude Desktop |
| **Свой ключ API** | чат прямо в палитре NordLabAI: провайдер, ключ, «Проверить» |
| **Другая программа с ИИ** | выбираете программу — показываются готовые настройки MCP и куда их вставить |
| **Пока не знаю** | короткое объяснение разницы |

Самый простой путь для любой программы с ИИ, которая умеет выполнять команды на компьютере:
написать ей «Прочитай `C:\Program Files\NordLabAI\docs\ai-setup.md` и подключи NordLab» —
[`docs/ai-setup.md`](docs/ai-setup.md) это пошаговая инструкция для ИИ (поставить Node.js при
необходимости, прописать сервер, проверить Archicad). Подробно о сервере — [`mcp/README.md`](mcp/README.md).
Проверка: Archicad с проектом открыт, в новом чате — «Проверь статус Archicad через NordLab».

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
python tools\fetch_catalog.py           # каталог (один раз после клонирования)
python tools\test_all.py --source      # без Archicad и без сборки; то же гоняет GitHub Actions
python tools\test_all.py               # на машине разработчика: ещё plugins\, подписи, сценарии
python tools\live_checks.py            # на живом проекте через JSON API Archicad
```

`test_all.py` проверяет артефакты сборки, каталог и подписи, рецепты, сценарии, синтаксис страниц,
node-наборы (`check_scenario_vars.js`, `check_journal.js`, `check_command_labels.js`,
`check_tool_result.js`, `check_unsafe.js`, `mcp/test/test.js`), что движок сгенерирован из
`vendor/tapir` и каталог совпадает с ним, отсутствие BOM в поставляемых JSON, лицензионные файлы.

## Структура

```
CMakeLists.txt          сборка add-on
src/                    C++: меню, палитры, мост JS, чат, встроенный движок команд, документы, сценарии, журнал
vendor/tapir/           исходники движка команд (Tapir 2.1.0, MIT) с четырьмя локальными правками
mcp/                    MCP-сервер NordLab (Node, без зависимостей) и пакет для Claude Desktop
RFIX/                   HTML-палитры (app, settings, commands, scenario, help), UI-кит, ресурсы
RINT/NordLabAI.grc      меню и описания палитр
catalog/                сгенерированный каталог команд (в git не хранится)
dist/<ver>/             собранные .apx по версиям Archicad
installer/              WiX-проект MSI и скрипт регистрации
tools/                  сборка, каталог, подписи, тесты, упаковка сценариев, установщик
docs/                   знания, спеки, инструкция для ИИ (ai-setup.md), заметки о выпуске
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
