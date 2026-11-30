# Состояние проекта NordLabAI

**Обновлено:** 2026-11-24  
**Платформа:** Windows x64, Archicad 27, API DevKit 27.6003  
**Текущая сборка:** `plugins\NordLabAI.apx` — **920 064 байта** (собрана 2026-11-24, JS OK)  
**Статус:** Windows-версия собрана и в целом работает; Mac-версия ещё не начата.

Этот файл — точка входа для продолжения работы. Он описывает, что уже сделано, как это
устроено, где лежат файлы и что делать дальше по порядку.

---

## 1. Что это за проект

**NordLabAI** — C++ add-on для Archicad 27 с ИИ-палитрами:

- чат с DeepSeek (Ask / Plan / Create / Agent);
- вызовы команд Tapir из чата и из сценариев;
- рабочие области и диалоги с историей;
- «План» — промежуточный артефакт для реализации;
- **сценарии** — сохранённые «плагины» с параметрами, палитрой и шагами выполнения;
- чтение документов (Excel/PDF через DeepSeek Files API) и запись CSV;
- встроенные палитры на HTML/CSS/JS внутри CEF, без локального HTTP-сервера.

Ключевая идея: пользователь настраивает сценарий **в диалоге**, сохраняет его как пакет данных,
а потом запускает из палитры с параметрами — без компиляции отдельного `.apx`.

### 1.1 Tapir и NordLabAI — разные дополнения

Это важно не путать: **Tapir — не часть NordLabAI**, это отдельный продукт.

| | Tapir | NordLabAI |
|---|---|---|
| Что это | дополнение Enzyme APD (MIT) с JSON-командами | наш плагин с ИИ-палитрами |
| Где живёт | свой `.apx` в Add-On Manager | свой `.apx` в Add-On Manager |
| Что делает | исполняет команды над моделью Archicad | готовит задачу, выбирает команды, показывает результат |
| Как связаны | NordLabAI → HTTP JSON `127.0.0.1:19723`, namespace `TapirCommand` | |

Следствия:

- **Своя область работы.** Северный мост — только HTTP: нет линковки, нет общих заголовков и
  общей памяти. Нейросеть работает в процессе Archicad, а Tapir — отдельное дополнение; они
  обмениваются JSON-запросами и ответами.
- **Свой каталог команд.** 789 команд в `catalog/` — это **наша копия** документации Tapir
  (`docs/commands.json`, тег 2.0.0 в `catalog/meta.json`), собранная `tools/fetch_catalog.py`:
  имя, группа, описание, `inputSchema`, `outputSchema`, пример. Мы не спрашиваем у Tapir схему на
  каждый запрос — читаем свою копию; Tapir нужен только для **исполнения**.
- **Свои подписи и рецепты.** `labels.json` (RU/EN/ES/DE), `glossary.json`, `recipes.json`,
  `unsafe_commands.json` — тоже наши данные, а не Tapir.
- **Обновление Tapir = пересборка каталога.** При смене версии Tapir: `python tools/fetch_catalog.py
  --tag <версия>`; при расхождении `tapirTag` плагин предупреждает.
- **Лицензии.** Наша копия каталога сохраняет MIT-уведомление Enzyme APD (см. `THIRD_PARTY_NOTICES.md`).

Поэтому при установке в Add-On Manager видно **две записи**: Tapir и NordLabAI — обе нужны,
но это разные дополнения с разными задачами.

---

## 2. Что готово

### 2.1 Платформа и сборка

- [x] C++17, CMake, MSVC toolset **v142**, DevKit 27.6003.
- [x] `DG::Palette` + `DG::Browser` (CEF/Chromium); HTML загружается через `LoadHTML`.
- [x] JS-мост `RegisterAsynchJSObject` → Promise + `pollEvents`; `ExecuteJS` для push-событий.
- [x] Четыре палитры: **Application**, **Settings**, **Commands** (библиотека сценариев),
      **Scenario** (8 слотов).
- [x] Ресурсы `RINT/NordLabAI.grc` и `RFIX/NordLabAIFix.grc` (DATA 100–104).
- [x] Сборка штатная: `plugins\NordLabAI.apx`; при занятом файле — fallback-имя.
- [x] Локализация меню по языку Archicad и Lucide-иконки (Application).

### 2.2 Application-палитра

- [x] 4 режима: **Ask** (только чтение), **Plan** (план), **Create** (сценарии, без изменений
      модели), **Agent** (изменяющие команды с подтверждением).
- [x] Чат с DeepSeek, потоковые/асинхронные ответы, Stop.
- [x] Tool-calling: каталог команд Tapir, точные схемы, вызовы, dry-run.
- [x] Левая колонка: рабочие области и диалоги; переименование, удаление.
- [x] Правая панель «Context»: план, сценарий, файлы; **свёрнута по умолчанию**.
- [x] Старый план не показывается в чужих диалогах; кнопка очистки плана.
- [x] Новый дизайн: широкий чат (max 720 px), отступы, крупнее шрифт, сегментированные
      режимы, кнопка отправки-иконка, шапка с иконками.
- [x] Иконки **Lucide** (ISC) — инлайн-SVG-спрайт, без CDN.
- [x] Меню/заголовки палитр следуют языку Archicad: RUS/DE/ES, иначе English.
- [x] Подписи команд на языке палитры (`catalog/labels.json`), бейдж риска и человеческая
      сводка параметров в карточке подтверждения; подтверждение — только удаление и
      массовые изменения (от 10 элементов). Сырое имя и JSON — в свёрнутых «подробностях».
- [x] Вложения в диалог: скрепка в поле ввода, до 5 файлов на сообщение, копия в
      `data/in/attachments/<диалог>/`, отправка документ-блоком в том же сообщении;
      список файлов хранится в записи диалога и восстанавливается при открытии.
- [x] Журнал прогонов `.nordlab\journal.jsonl`: команда, статус, хэш параметров,
      элементы; тул `history_find` для модели и вопрос «уже выполнялось, повторить?»
      при повторе write/delete с теми же параметрами в течение 10 минут.

### 2.3 Рабочие области и диалоги

- [x] `%APPDATA%\NordLabAI\workspaces.jsonl` — реестр рабочих областей.
- [x] Рабочая область по умолчанию: `Documents\NordLabAI Workspaces\<name>`.
- [x] Диалоги: `...\.nordlab\dialogs\*.json`; история ролей user/assistant/tool.
- [x] Создание, открытие, переименование, удаление; счётчик сообщений.
- [x] Переименование и удаление **рабочих областей** (удаляется запись, папка остаётся).
- [x] Удаление **диалога** кнопкой × с подтверждением.
- [x] Инструкции рабочей области: `.nordlab\instructions.md`, до 8000 символов, идут
      в каждый system prompt этой области (редактор — модальное окно в палитре).

### 2.4 План

- [x] `%APPDATA%\NordLabAI\plan.json`; шаги `title`/`detail`, до 20.
- [x] Инструмент `plan_write`; кнопка «Реализовать» переключает в Agent.
- [x] `dialogId` в плане: показывается только для своего диалога; старые планы — только в Plan.
- [x] Очистка плана кнопкой ×.

### 2.5 Сценарии

- [x] Пакет: `scenarios\<id>\scenario.json`, опционально `ui.html`, `versions\<epoch>\`.
- [x] Удаление из библиотеки «Команды»: × на карточке (два клика), пакет уезжает в
      `trash\<дата>\scenarios\<id>`; история не теряется безвозвратно.
- [x] Манифест: `schema`, `id`, `title`, `description`, `version`, `status`, `aiSteps`,
      `params[]`, `design{}`, `steps[]`.
- [x] Типы параметров: text, textarea, number/int, length, bool, enum, story, layer,
      attribute, file.
- [x] Дизайн: preset `compact`/`comfortable`, layout, accent, showHelp; кастомный HTML.
- [x] Шаги: `resolve` (Story/Layer/Attribute), `call` (Tapir), `ai.extractTable`
      (Excel → строки), `csv.write`.
- [x] Переменные `{{name}}`; точный placeholder сохраняет тип значения.
- [x] Переменные читаются по путям: `{{found.elements[0].elementId.guid}}`; недостижимый
      путь останавливает прогон и перечисляет известные переменные.
- [x] Параметры шага проверяются по схеме каталога, включая типы (reject до Archicad).
- [x] Сценарий статически проверяется до сохранения и теста: каждый `{{путь}}` сверяется
      с `outputSchema` шага-источника, ключи и enum — с `inputSchema`.
- [x] Рецепты (`tools/recipes.json` → `catalog/recipes.json`): тул `recipe_find` даёт
      выверенную цепочку команд вместо изобретения своей.
- [x] Значения по проекту: `values.json`; кэш контекста.
- [x] 8 слотов палитры с фиксированными GUID (B4444444-…-41…48).
- [x] Мост `NordLabScenario`: `context/submit/dryRun/run/cancel/close/reload/poll/save`.
- [x] Dry-run: AI/CSV шаги пропускаются, Tapir — с `dryRun`, если схема поддерживает.
- [x] Undo: показывается число шагов; каждый изменяющий вызов Tapir — отдельный шаг.
- [x] Создание из Create-режима: `scenario_write` → `scenario_preview` → `scenario_save` →
      `scenario_test`; изменяющие команды в Create блокируются.
- [x] UI-кит `nordlab-ui.css` + автоинъекция в шаблон и `ui.html`; `docs/ui-kit.md`.

### 2.6 Документы и CSV

- [x] `doc_read` через DeepSeek Files API (multipart `/files`, `purpose` до `file`).
- [x] `doc_start` — фоновая загрузка; `doc_info`/`doc_cleanup`; OCR через `v1/tools/ocr`.
- [x] Кэш SHA-256 в `data\tmp\docs-cache.jsonl`; модель `deepseek-flash` для документов.
- [x] Excel читается как документ и превращается в строки в сценарии.
- [x] `csv.write` только в `data/out` или `data/tmp`, разделитель/BOM из настроек.
- [x] PDF/OCR в сценариях **отложены** (по решению этапа 3).

### 2.7 Файлы, настройки, безопасность

- [x] Корень по умолчанию: `Documents\NordLabAI`; можно изменить в Settings.
- [x] Структура: `scenarios\`, `data\in` (чтение), `data\out`, `data\tmp`, `trash\`.
- [x] Path guard: канонизация внутри корня, запрет `..`, абсолютных путей, диска, двоеточия;
      запись только в разрешённые папки.
- [x] Аудит `data\tmp\audit.jsonl`; самотест папок 10/10.
- [x] Settings: корень, облако, модель, CSV (разделитель/BOM), импорт/экспорт.
- [x] Облачные загрузки по умолчанию выключены; нужен тумблер + ключ.

### 2.8 Меню и язык

- [x] `NordLabLocalization`: чтение `serverInfo.language` в `CheckEnvironment`.
- [x] `RUS` → RU, `GER`/`DEU` → DE, `ESP`/`SPA` → ES, иначе EN.
- [x] `ACAPI_MenuItem_SetMenuItemText` для пунктов 1–3; локализованы имя/описание аддона
      и заголовки палитр.
- [x] Язык веб-интерфейса — отдельно, из Settings (EN/ES/DE/RU).

---

## 3. Как это работает

### 3.1 Старт и меню

1. `CheckEnvironment` читает язык Archicad, задаёт имя/описание аддона.
2. `RegisterInterface` регистрирует меню `NordLab` (ресурс 32500).
3. `Initialize` ставит обработчик меню, локализует пункты, регистрирует колбэки палитр.
4. Палитры создаются лениво при первом открытии; повторное открытие показывает существующую.
5. `DestroyAll` вызывается при выходе из Archicad.

**Диагностика загрузки.** При старте плагин дописывает в `%TEMP%\nordlab-startup.log` дату сборки и
коды ошибок: `registerMenu`, тексты пунктов меню 1–4, обработчики событий, регистрация палитр. Это
единственный надёжный способ понять, какая сборка реально загружена в Archicad и создался ли пункт
«Помощь»: старый `.apx` даёт меню из трёх пунктов, хотя файл на диске уже новый.

### 3.2 Мост JS ↔ C++

- `NordLab` — общий мост Application/Settings/Commands.
- `NordLabScenario` — отдельный мост палитры сценария.
- Вызовы возвращают Promise; C++ может пушить события через `ExecuteJS`.
- Долгие операции (HTTP, Tapir, документы) идут в worker-потоках; UI опрашивает `pollEvents`.
- Локальный HTTP-порт не используется.

### 3.3 Чат и инструменты

1. Страница вызывает `chatStart`/`chatSend`.
2. Вложения (если есть) сначала уходят в Files API (`docStart`), в сообщение попадают
   блоки `{type:'file', file_id}`; модель работает на `docModel` (`deepseek-flash`).
3. C++ собирает запрос к DeepSeek `chat/completions` с tool definitions.
4. Ответ с `tool_calls` → приложение вызывает `tapirCall`/`tapirStart`, возвращает результат.
5. Цикл повторяется до финального ответа; события идут в чат.
6. Изменяющие команды в Agent: карточка подтверждения только для удаления и массовых
   изменений (≥10 элементов), остальное — строкой в логе. Кнопки и тексты карточки —
   на языке палитры, галочка «не спрашивать эту команду» действует до перезапуска.
7. Ask — только чтение; Plan — пишет `plan.json`; Create — пишет манифест сценария.

### 3.4 Сценарий: создание и запуск

**Создание:**
1. Пользователь в Create описывает сценарий.
2. ИИ вызывает `scenario_write` (id, title, params, steps, design).
3. `scenario_ui_write` — опциональная кастомная страница.
4. `scenario_preview` открывает палитру предпросмотра.
5. `scenario_save` фиксирует версию; `scenario_test` делает dry-run.

**Запуск:**
1. Application или Commands открывает палитру слота (`scenarioOpen`).
2. Палитра получает `context()`: манифест, значения, списки Story/Layer/Attribute/файлов.
3. Пользователь меняет параметры → `submit(JSON)`.
4. `run()`/`dryRun()` запускает executor в C++.
5. События `poll()` отображаются в логе; по завершении — `done`/`error`.
6. Кнопка Save сохраняет значения; Reload перезагружает контекст.

### 3.5 Документы

- `doc_start` загружает файл в DeepSeek Files API и кэширует по SHA-256.
- `doc_read` возвращает текст/структуру; для Excel — табличные строки.
- `ai.extractTable` в сценарии: `doc_read` → модель → JSON-строки → `csv.write`.
- Без облачного тумблера загрузка запрещена.

### 3.6 Безопасность

- Веб-страница не имеет прямого доступа к FS/Tapir — только через мост.
- Любой путь проверяется path guard; запись только в `scenarios`, `data/out`, `data/tmp`,
  `trash`.
- Кастомный `ui.html` — данные, не код; прямой доступ к API запрещён; лимит 2 МБ.

### 3.7 Undo

- Tapir оборачивает каждый изменяющий вызов отдельно.
- Палитра показывает `undo: N step(s)`.
- Настоящий один Undo возможен только при будущем нативном executor в C++.

---

## 4. Структура проекта

```
NordLabAI/
├─ CMakeLists.txt
├─ README.md
├─ PROJECT_STATE.md              ← этот файл
├─ src/
│  ├─ Main.cpp                   старт, меню, локализация
│  ├─ NordLabPalette.*           Application/Settings/Commands + мост
│  ├─ NordLabScenarioPalette.*   8 слотов палитры сценария
│  ├─ NordLabScenarios.*         хранение сценариев, версии, values
│  ├─ NordLabSettings.*          settings.json, пути
│  ├─ NordLabWorkspace.*         рабочие области и диалоги
│  ├─ NordLabHttp.*              HTTP (WinHTTP)
│  ├─ NordLabAsync.*             worker-потоки, события
│  ├─ NordLabDocs.*              Files API, OCR, SHA-256
│  ├─ NordLabFiles.*             корень, path guard, CSV, экспорт
│  ├─ NordLabCatalog.*           каталог команд Tapir
│  ├─ NordLabLocalization.*      язык Archicad → меню/заголовки
│  └─ ...
├─ RFIX/
│  ├─ app.html                   Application UI
│  ├─ settings.html              Settings UI
│  ├─ commands.html              библиотека сценариев
│  ├─ scenario.html              палитра сценария
│  ├─ nordlab-ui.css             UI-кит (DATA 104)
│  └─ NordLabAIFix.grc           ресурсы DATA 100–104
├─ RINT/NordLabAI.grc            меню, строки, диалоги
├─ RFIX.mac/Info.plist           заготовка для Mac
├─ catalog/commands/*.json       789 команд Tapir
├─ catalog/labels.json           подписи команд (en/ru/es/de), риск, группы
├─ catalog/labels.review.tsv     таблица для вычитки подписей человеком
├─ catalog/glossary.json         мультиязычный тезаурус терминов
├─ docs/
│  ├─ knowledge.md               основной журнал знаний
│  ├─ architecture-v2.md         архитектура v2: движок, cad-слой, AC27–30
│  ├─ plan-engine-and-installer.md  план движка, установки, MCP
│  ├─ api-coverage-27.6003.md    покрытие API Archicad и что добавить
│  ├─ data/api-coverage-2026-11-11.json  снимок отчёта покрытия (вход скриптов)
│  ├─ spec-palettes.md
│  ├─ spec-ai-documents.md
│  ├─ spec-scenario-palette.md
│  ├─ plan-ai-scenarios.md
│  ├─ ui-kit.md
│  ├─ app-preview.png
│  └─ ui-preview.png
├─ tools/
│  ├─ build.ps1
│  ├─ api_coverage.py            сверка покрытия API по установленному DevKit
│  ├─ api_blindspots.py          символы DevKit, которых нет в снимке покрытия
│  ├─ gen_command_labels.py      генератор catalog/labels.json (кэш, glossary, валидация)
│  ├─ check_command_labels.js    проверка чистых функций UI без Archicad (node)
│  ├─ check_journal.js           проверка хэша/статусов журнала без Archicad
│  ├─ check_scenario_vars.js     проверка переменных сценария и типов параметров
│  ├─ recipes.json               выверенные цепочки команд для recipe_find
│  └─ tapir_client.py            минимальный JSON-клиент к 127.0.0.1:19723
├─ build/Release/NordLabAI.apx
└─ plugins/NordLabAI.apx
```

---

## 5. Сборка и запуск (Windows)

```powershell
cd D:\Tapir_Test\NordLabAI
powershell -ExecutionPolicy Bypass -File tools\build.ps1
```

- DevKit: `C:\Program Files\Graphisoft\API Development Kit 27.6003`
- Результат: `build\Release\NordLabAI.apx`, копируется в `plugins\NordLabAI.apx`.
- Если Archicad запущен и файл занят — сборка пишет `NordLabAI-<время>.apx`; закройте
  Archicad и повторите.
- Установка: Options → Add-On Manager → Add → `plugins\NordLabAI.apx` → перезапуск Archicad.
- JS-проверка:
  ```powershell
  python -c "import re,io,os; s=io.open(r'RFIX\app.html',encoding='utf-8').read(); io.open(os.path.join(os.environ['TEMP'],'app.html.js'),'w',encoding='utf-8').write('\n'.join(re.findall(r'<script>(.*?)</script>', s, re.S))); print('ok')"
  node --check "$env:TEMP\app.html.js"
  ```

Проверено ранее:
- самотест папок — 10/10;
- Node-тест executor сценариев — 14/14 (Excel→CSV, dry-run, парсинг JSON);
- JS app/scenario/commands — синтаксис OK.

---

## 6. Пути данных

| Что | Где |
|---|---|
| Настройки | `%APPDATA%\NordLabAI\settings.json` |
| Рабочие области | `%APPDATA%\NordLabAI\workspaces.jsonl` |
| План | `%APPDATA%\NordLabAI\plan.json` |
| Корень ИИ | `Documents\NordLabAI` (настраивается) |
| Сценарии | `<root>\scenarios\<id>\` |
| Входные файлы | `<root>\data\in` (только чтение) |
| Выход CSV | `<root>\data\out` |
| Временное/кэш | `<root>\data\tmp` |
| Корзина | `<root>\trash` |
| Рабочие области по умолчанию | `Documents\NordLabAI Workspaces\<name>` |

---

## 7. Ограничения и известные проблемы

- **Mac-версия не собрана.** Код использует WinHTTP, BCrypt, Win32-пути/диалоги/ShellExecute;
  нужен macOS + DevKit для Mac + Xcode, либо CI macOS. Windows-DevKit не подходит.
- PDF/OCR в сценариях отложены; Excel — только чтение.
- `foreach`/`expect` в executor не реализованы.
- Нет отдельного C++ executor для запуска сценария из Commands без открытой Application.
- Нет настоящего одного Undo (только N шагов Tapir).
- Нет экспорта/импорта сценария одним файлом.
- Живой прогон Excel→CSV в Archicad 27 ещё не подтверждён (нужен ключ + облако).
- Иконки Lucide пока только в Application; палитра сценария — текст.
- Списки значений атрибутов ограничены; нужны доработки.
- Языковой код русской Archicad предполагается `RUS`; если фактический другой — добавить.
- При запущенной Archicad сборка может дать fallback-имя `.apx`.

---

## 8. Бэклог по порядку

### P0 — проверить текущую сборку

1. Перезапустить Archicad, открыть Application.
2. Проверить новую шапку, Lucide-иконки, режимы, отправку.
3. Проверить меню: RU-версия → «Приложение / Настройки / Сценарии»; иначе English.
4. Проверить, что старый план не появляется в Ask/Agent и очищается ×.
5. Открыть палитру сценария `plan-signature`, сделать dry-run.

### P1 — живой Excel → CSV

- Загрузить Excel в `data\in`, включить облако + ключ.
- Запустить сценарий `ai.extractTable` → `csv.write`.
- Проверить файл в `data\out`, логи, отмену.

### P2 — экспорт/импорт сценария

- Один `.nlab.json` (манифест + `ui.html` + метаданные) или zip.
- Команды `scenarioExport`/`scenarioImport`, проверка id/конфликтов.
- UI: экспорт из палитры, импорт из библиотеки.

### P3 — executor и Undo

- C++ executor, чтобы запускать сценарии из Commands без Application.
- Один нативный Undo на весь сценарий (если возможно через API).
- `foreach`/`expect`, условия, значения по умолчанию.

### P4 — Mac

- macOS + Xcode CLT + Archicad 27 Mac + DevKit 27 Mac.
- Портировать: HTTP (libcurl/NSURLSession), SHA-256 (CommonCrypto), файлы/диалоги,
  путь бандла; `tools/build-mac.sh`; universal `arm64;x86_64`.
- Собрать `.bundle`, установить, проверить в Archicad; при необходимости — CI macOS.

### P5 — полировка

- Lucide-иконки в палитре сценария и настройках.
- Поиск по диалогам/сценариям; горячие клавиши.
- Дополнительные типы параметров (атрибуты с индексами, материалы и т.п.).
- Локализация содержимого палитры сценария (сейчас английские кнопки).

---

## 9. Принятые решения

- Один глобальный корень; облачные загрузки — один тумблер.
- Вывод только CSV; Excel — только чтение; PDF/OCR позже.
- Сценарии — **пакеты данных**, не компилируемые `.apx`.
- Одна палитра сценария с 8 слотами, не окно на каждый сценарий.
- Нет локального HTTP-порта: HTML грузится в CEF, обмен через мост.
- Пресеты дизайна + опциональный кастомный HTML (лимит 2 МБ).
- Провайдер — DeepSeek; документная модель — `deepseek-flash`.
- Undo показывается числом шагов; один Undo — только с нативным executor.
- Язык меню — по Archicad; язык веб-UI — из Settings.

---

## 10. Важные заметки для продолжения

- **Не использовать `Set-Content` для UTF-8 документов** — раньше портило кириллицу.
  Писать через `write`/Python с `encoding='utf-8'`.
- Перед перезаписью файла — прочитать; для правок использовать `edit`.
- Сборка при запущенной Archicad может не скопировать `.apx` — проверять имя файла.
- Веб-страницы не должны напрямую обращаться к FS/Tapir — только через мост.
- Новые функции сценариев добавлять в манифест с `schema` и обратной совместимостью.
- После изменений JS проверять `node --check`; после C++ — сборку и размер `.apx`.
- Документация: сначала `docs/knowledge.md`, затем профильные `docs/spec-*.md`.

### С чего начать следующий сеанс

1. Прочитать этот файл.
2. Проверить P0 (перезапуск и меню/иконки).
3. Выбрать P1 (живой Excel→CSV) или P2 (экспорт/импорт).
4. Mac — отдельной веткой, только при наличии macOS-среды.

---

## 11. История ключевых этапов

- **2026-11-2x** — базовый add-on, меню, палитры, мост, чат DeepSeek, Tapir-инструменты.
- **2026-11-2x** — рабочие области/диалоги, Settings, документы, Excel/PDF, CSV.
- **2026-11-2x** — сценарии: манифест, параметры, палитра, dry-run, версии, UI-кит.
- **2026-11-24** — редизайн Application: широкая колонка, скрытый старый план, контекстная
  панель, Lucide-иконки, локализация меню по языку Archicad.
- **2026-11-24** — сборка 920 064 байта; JS OK; Mac-порт запланирован (P4).
