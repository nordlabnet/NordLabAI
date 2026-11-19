# NordLabAI — плагин Archicad с ИИ-палитрами

Аддон для Archicad 27: три палитры (Приложение / Настройки / Команды) поверх встроенного
браузера, чат с DeepSeek, агентские инструменты через Tapir, режим «План», рабочие области
с историей диалогов.

## Быстрый старт

Требуется: Archicad 27, API Development Kit 27.6003, Visual Studio 2022 (toolset **v142**),
CMake 3.16+, Python 3.12, установленный [Tapir](https://github.com/ENZYME-APD/tapir-archicad-automation).

```powershell
# 1. каталог команд Tapir (в git не лежит — генерируется)
python tools/fetch_catalog.py --tag 2.0.0

# 2. сборка аддона
powershell -ExecutionPolicy Bypass -File tools\build.ps1

# 3. загрузка в Archicad
#    Options > Add-On Manager > Edit List of Available Add-Ons > Add
#    -> plugins\NordLabAI.apx, затем перезапустить Archicad
```

В палитре «Настройки» задайте ключ DeepSeek (и, при желании, Brave Search для `web_search`).

## Идентичность аддона (главное)

| Поле | Значение |
|---|---|
| Название | **NordLabAI** |
| Developer ID | **947022919** |
| MDID (local ID) | **3866840139** |
| Целевая версия (по умолчанию) | Archicad 27 / ADK 27.6003 |

Подробности и точный сниппет ресурса — [`docs/addon-identity.md`](docs/addon-identity.md).

## Структура

```
NordLabAI/
├─ docs/           знания, решения, спецификации
│  ├─ addon-identity.md   идентификаторы аддона (MDID, Developer ID)
│  ├─ knowledge.md        накопленная база знаний по API/сборке/палитрам
│  └─ ideas.md            идеи и бэклог фич
├─ src/            C++ код аддона (Main.cpp, палитра, мост, команды)
├─ web/            HTML/CSS/JS — содержимое палитры
├─ installer/      Inno Setup скрипты и ассеты
├─ plugins/        собранные .apx (готовые к установке)
└─ tools/          вспомогательные скрипты (сборка, установка, отладка)
```

## Статус

- [x] Создана структура папки
- [x] Зафиксированы Developer ID и MDID
- [x] **M0: каркас собирается** — три пункта меню, три палитры с HTML-страницами и JS-мостом
      (`build/Release/NordLabAI.apx`, копия в `plugins/`)
- [ ] M0.5: проверить загрузку и палитры в живом Archicad 27
- [x] **M1a: транспорт до DeepSeek** — WinHTTP POST, настройки в `%APPDATA%\NordLabAI\settings.json`,
      кнопки «Сохранить» / «Тест соединения», чат с историей и системным промптом по режиму
- [ ] M1b: SSE-стриминг (сейчас ответ приходит целиком)
- [ ] M1c: ключ в DPAPI вместо открытого JSON
- [x] **M2a: инструмент `tapir(command, params)`** — мост к `127.0.0.1:19723`, агентский цикл
      с tool_calls (до 8 итераций), журнал вызовов в чате; Ask/Plan инструментов не получают
- [x] **M2b: каталог команд в папке плагина** — `plugins\catalog\`: 789 команд Tapir 2.0.0
      с развёрнутыми схемами; модель ищет (`tapir_list`), читает схему (`tapir_schema`), выполняет (`tapir`)
- [x] **M2c: 4 языка** — интерфейс EN/ES/DE/RU + многоязычный тезаурус (`catalog/glossary.json`),
      поиск по каталогу понимает запрос на любом из четырёх
- [ ] M2d: подтверждение опасных действий (`dryRun` перед удалением) — ещё не сделано
- [x] **M3: режим «План»** — `plan_write` → `plan.json`, панель справа с шагами,
      кнопка «＋» (шаг в диалог) и **Реализовать / Build** (переход в Агента), read-only фильтр в коде
- [ ] M3b: поиск в интернете в режиме «План» (нужен внешний поисковый API)
- [x] **M3c: рабочие области и история** — `workspaces.jsonl`, диалоги как `.jsonl` внутри
      `<workspace>\.nordlab\dialogs\`, список в левой панели, история пишется и восстанавливается
- [x] **M4a: подтверждение опасных действий** — `dryRun`-предпросмотр + карточка «Выполнить/Отмена»
      в чате; отмена (и кнопка «Стоп») прерывает весь ход
- [ ] M4b: сохранение сессии как рецепта + реестр команд и кнопки
- [ ] M4c: поиск в интернете для режима «План»
- [ ] M3: реестр команд, сетка кнопок, запуск, лог, dry-run
- [ ] Инсталлятор

## Сборка

```powershell
powershell -ExecutionPolicy Bypass -File tools\build.ps1
```

Обязателен toolset **v142** (`-T v142`) — DevKit 27 не собирается на v143.

## Что уже есть в M0

| Палитра | Ресурс | Что показывает |
|---|---|---|
| Application | `GDLG 32500`, `DATA 100` | каркас чата: проекты/диалоги, сообщения, режимы Ask/Plan/Agent |
| Settings | `GDLG 32501`, `DATA 101` | форма: провайдер DeepSeek, ключ, модель, параметры |
| Commands | `GDLG 32502`, `DATA 102` | сетка кнопок, генерируемая из JS-реестра |

JS-мост (проверка в правом верхнем углу каждой палитры): `window.NordLab.ping()`
и `window.NordLab.identity()`.


## Важно про место хранения

Исходники держим здесь, а не в `C:\Program Files\Graphisoft\API Development Kit 27.6003\Examples\`,
потому что:
- запись в `Program Files` требует прав администратора на каждое сохранение;
- папка ADK удаляется/перезаписывается при обновлении DevKit;
- git и сборка в Program Files работают неудобно.

В CMake путь к DevKit задаётся отдельно:

```cmake
set (AC_API_DEVKIT_DIR "C:/Program Files/Graphisoft/API Development Kit 27.6003" CACHE PATH "")
```
