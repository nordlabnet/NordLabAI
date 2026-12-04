# База знаний — Archicad add-on + HTML-палитра

Собрано в ходе исследования 2026-11-18. Всё проверено на этой машине.

## Окружение

| Компонент | Значение |
|---|---|
| ADK | `C:\Program Files\Graphisoft\API Development Kit 27.6003` (также 26.7000, 27.3001, 28.4001, 29.3100) |
| Archicad | 26, 27, 28 — установлены (`C:\Program Files\Graphisoft\Archicad <N>`) |
| CMake | 4.0.0 |
| Компилятор | Visual Studio Community 2022 17.14 (CMakeLists примеров просят toolset `v142`) |
| Python | 3.12 (нужен для `Support/Tools/CompileResources.py`) |
| Ресурсы | `Support/Tools/Win/ResConv.exe` + GTK-DLL |
| WiX | `C:\Users\count\.dotnet\tools\wix.exe` (есть, если понадобится MSI) |

## Структура DevKit

- `Documentation/HTML` — доки: **DialogManager** (DG — палитры/диалоги), ModelAccess, Geometry, GSRoot…
- `Examples/` — 60+ аддонов. Ключевые для нас:
  - `Browser_Control` — **эталон HTML-палитры** (`Src/BrowserPalette.cpp`, 277 строк + `RFIX/Selection_Test.html`)
  - `Browser_Repl` — развитая версия того же (26 КБ кода, HTML 51 КБ, много хелперов)
  - `DG_Test` — нативные контролы DG
  - `Panel_Test` — вкладки в штатные диалоги
  - `Open_Ai_Connect` — минимальный аддон с **готовой рабочей папкой `build/`** (значит сборка на машине проходила)
- `Support/Inc` — `ACAPinc.h`, `MDIDs_Public.h`, `MDIDs_APICD.h`, `APIdefs_*.h`
- `Support/Lib/ACAP_STAT.lib`, `Support/Modules/*` — линковка

## HTML-палитра: как это работает

```cpp
// 1. Палитра = DG::Palette + DG::Browser (встроенный Chromium — CefSharp в Archicad 27\GSCEF)
BrowserPalette::BrowserPalette () :
    DG::Palette (ACAPI_GetOwnResModule (), BrowserPaletteResId, ACAPI_GetOwnResModule (), paletteGuid),
    browser (GetReference (), BrowserId)
{ Attach (*this); BeginEventProcessing (); InitBrowserControl (); }

// 2. Загрузка HTML
browser.LoadHTML (LoadHtmlFromResource ());   // из ресурса 'DATA' 100

// 3. Свой JS-мост (любой набор методов — не ограничен, в отличие от Tapir)
JS::Object* js = new JS::Object ("ACAPI");
js->AddItem (new JS::Function ("GetSelectedElements", [] (GS::Ref<JS::Base>) {
    return ConvertToJavaScriptVariable (GetSelectedElements ());
}));
browser.RegisterAsynchJSObject (js);

// 4. Push в страницу (без опроса!)
browser.ExecuteJS ("UpdateSelectedElements ()");

// 5. Регистрация палитры (место в меню, Hide/Show, запоминание позиции)
ACAPI_RegisterModelessWindow (GS::CalculateHashValue (paletteGuid), PaletteControlCallBack,
    API_PalEnabled_FloorPlan + … + API_PalEnabled_DocumentFrom3D, GSGuid2APIGuid (paletteGuid));
```

**Вывод:** встроенный браузер — Chromium, значит современный CSS/JS (flexbox, ES2020) работает.

## Динамические кнопки

### HTML (наш основной путь)

`DG::Browser` — Chromium, значит кнопки это обычные DOM-элементы: любое количество,
создание/удаление в рантайме, группы, иконки, поиск, свои стили. Список команд берём из JSON
и рендерим сетку кнопок в JS.

### Нативно (DG) — тоже возможно

Из `Support/Modules/DGLib/DGButton.hpp`:

```cpp
Button (const Panel& panel, short item);                     // из ресурса
Button (const Panel& panel, const Rect& rect,                // ← создание в рантайме!
        ButtonType type = Normal, FrameType frameType = Frame);
```

То есть кнопку можно создать программно с произвольной геометрией, без записи в ресурс.
Аналогично: `IconButton (panel, rect, ButtonForm, FrameType)`,
`SplitButton (panel, rect, ButtonForm)`, `CustomSplitButton (panel, rect, ButtonForm)`.
Есть также `DGUserControl.hpp` — свои контролы.

## Готовые модули DevKit (важно для LLM-транспорта)

| Модуль | Что даёт |
|---|---|
| `Support/Modules/HTTP` | HTTP-клиент: `ClientConnection`, `Request`, `Response`, `BasicAuthentication`, `RedirectManager`, `HTTPImp.LIB` |
| `Support/Modules/SecureCommunication` | TLS |
| `Support/Modules/Network` | `Socket`, `ServerSocket`, `InternetAddress` — можно поднять свой локальный JSON-API |
| `Support/Modules/JavaScriptEngine` | `JS::Object`, `JS::Function`, `JS::Value` — мост в палитру |
| `Support/Modules/JSON`, `RapidJSON` | разбор/сборка JSON |

**Вывод:** обращаться к DeepSeek можно нативно через GS HTTP + TLS — ни WinHTTP, ни sidecar не нужны.
`ServerSocket` пригодится позже, если захотим отдавать наружу свой JSON-API (аналог Tapir на 19723).

## JS-мост: асинхронный (важно!)

`browser.RegisterAsynchJSObject (js)` — функции, отданные в страницу, **возвращают Promise**,
а сам объект появляется в `window` **с задержкой после `load`**. Правильный вызов:

```js
// 1. дождаться объекта (регистрируется после загрузки страницы)
for (let i = 0; i < 60 && !window.NordLab; i++) await new Promise(r => setTimeout(r, 50));

// 2. любой вызов — через await/then
const pong = await NordLab.ping ();
ACAPI.GetSelectedElements ().then (function (elemInfos) { … });   // как в примере DevKit
```

Симптомы, если вызывать синхронно: `[object Promise] is not valid JSON`,
`мост: нет` в шапке, «пустые» данные в списках. Проверено на живой палитре M0.5.

## M1: транспорт до DeepSeek (реализовано)

- `src/NordLabHttp.cpp` — POST JSON через **WinHTTP** (`winhttp.lib`), TLS системный, таймаут 180 с.
  `Windows.h` уже приходит из `APIEnvir.h` → `Win32Interface.hpp`, поэтому WinHTTP безопасен.
- `src/NordLabSettings.cpp` — `%APPDATA%\NordLabAI\settings.json`, минимальный плоский JSON:
  `{"provider","url","apiKey","model","mode","temperature","maxTokens"}`.
- Мост: `settingsLoad()`, `settingsSave(json)`, `dataDir()`, `chatSend(bodyJson)`.
  `chatSend` сам читает настройки и делает `POST {url}/chat/completions`.
- Эндпоинт проверен с этой машины: `HTTP 200`, модель `deepseek-chat` (ответ «🏓»).
- **Ограничение:** ключ пока хранится открытым текстом в `settings.json`.
  Перенести в DPAPI/Credential Manager — следующая итерация.

## M2: инструмент tapir — руки модели (реализовано)

**Сначала важное разграничение.** Tapir — чужое дополнение (Enzyme APD, MIT), не часть NordLabAI:
отдельный `.apx`, отдельный процесс, только JSON по HTTP. NordLabAI — наш плагин с ИИ-палитрами.
Каталог из 832 команд — **наша копия** документации Tapir (`docs/commands.json`, тег 2.1.0 →
`catalog/`), поэтому команды и схемы мы читаем локально, а к Tapir идём только за исполнением.
В менеджере дополнений Archicad это две разные записи, и обе нужны.

Схема «модель → действие в Archicad»:

```
JS: tool_calls из ответа DeepSeek
  → JS собирает конверт {"command":"API.ExecuteAddOnCommand", "parameters":{addOnCommandId{...}, addOnCommandParameters{...}}}
  → NordLab.tapirCall(envelope)  (Promise)
  → C++: WinHTTP POST http://127.0.0.1:19723/
  → Tapir → Archicad ACAPI
  → ответ уходит обратно в диалог как сообщение role="tool"
```

- Мост: `tapirCall(envelopeJson)`, `tapirPing()` (последний сам собирает `GetAddOnVersion`).
- Агентский цикл: до 50 итераций, каждый вызов и результат — отдельной строкой в чате.
- Ответ инструмента длиннее 20 000 символов не режется посреди JSON: модель получает короткую сводку
  (размер, поля, первые элементы массивов) и просьбу сузить запрос (`compactToolResult` в `RFIX/app.html`).
- Ask/Plan инструментов **не получают** (`tools` передаётся только в Agent).
- Проверено вживую: Tapir 2.0.0 отвечает; выделенный размер прочитан;
  `DeleteElements` с `dryRun:true` вернул `wouldDelete: true` — то есть «удалить выделенные размеры»,
  о котором просил пользователь, теперь выполнимо.

## M2b: каталог команд в папке плагина (реализовано)

Плагин не гадает — рядом с `.apx` лежит полный каталог Tapir **своего** релиза:

```
plugins\
├─ NordLabAI.apx
└─ catalog\
   ├─ meta.json                 {tapirTag:"2.1.0", commandCount:832, excluded:[4], archicadVersions:[25..30]}
   ├─ index.json                [{n:name, g:group, d:description, i:hasInput}] — 240 КБ, для поиска
   ├─ glossary.json             мультиязычный тезаурус (термин → ru/es/de), для поиска и подписей
   ├─ labels.json               {group, risk, en/ru/es/de} на каждую команду — подписи в UI
   ├─ labels.groups.json        переводы 25 названий групп (вход генератора)
   ├─ labels.review.tsv         таблица для вычитки человеком
   └─ commands\<Name>.json      832 файла, ~7,5 МБ: name, group, description,
                                inputSchema и outputSchema (полностью развёрнуты, без $ref),
                                example, docsUrl
```

- Источник: `docs/commands.json` из репозитория Tapir **на теге версии** (для нас `2.1.0`; с 2.1.0
  схемы лежат по группам в `docs/commands/<группа>.json`). Тег — тот же, что у `vendor/tapir`:
  832 команды движка = 832 команды каталога (`tools/check_engine_catalog.py`).
- `outputSchema` — форма ответа команды. Именно её не хватало модели: сценарий складывает
  в переменную распакованный ответ, и без схемы она гадала `{{found.elements}}` вместо
  чтения `{count, elements}`. Отдаётся тулом `tapir_schema` вместе с `inputSchema`.
- Генератор каталога: `python tools/fetch_catalog.py --tag 2.1.0`.
  В опубликованном файле ссылки двух видов — `#/$defs/X` и `#/X`; разворачиваются в
  `schemaDefinitions`, иначе модель видит `{"$ref": "#/Elements"}` и бесполезна.
- Генератор подписей: `python tools/gen_command_labels.py` (кэш `catalog/.labels-cache.json`,
  ключ — имя + хэш описания, поэтому повторный запуск не тратит токены; `--check` проверяет
  полноту, `--only A,B` переводит заново указанные команды, `--force` — все). Ручные правки —
  `tools/labels.override.json` (**в git**, `catalog/` игнорируется), генератор накладывает их
  поверх. Проверка чистых функций UI без Archicad: `node tools/check_command_labels.js`.
- Мост: `catalogIndex()`, `catalogMeta()`, `catalogGlossary()`, `catalogLabels()`,
  `catalogRecipes()`, `catalogCommand(name)`, `catalogStatus()`.
  Файлы ищутся в `<папка .apx>\catalog\`, затем в `%APPDATA%\NordLabAI\catalog\`.
  Папка модуля определяется `GetModuleHandleExW(FROM_ADDRESS)` + `GetModuleFileNameW`.
  Имя команды санитизируется до `[A-Za-z0-9_]` — из страницы нельзя выйти за папку.

### Подписи команд и подтверждения

Сырые имена Tapir (`CreateAssociativeDimensions`) в UI не показываются: `labels.json`
даёт короткую фразу на языке палитры, группу и класс риска (`read`/`write`/`delete`/
`interactive` — вычисляется по префиксу имени, без модели). Карточка подтверждения
показывает подпись, бейдж риска, человеческую сводку параметров (`paramSummary`:
«размеры: 1 · точек: 5»), а сырое имя и JSON — в свёрнутых «подробностях» для поддержки.

Политика подтверждений: спрашиваем **только** удаление и массовые изменения —
`write` от 10 элементов (`MASS_LIMIT`). Галочка «не спрашивать эту команду» живёт
в `SESSION_APPROVED` (память палитры) и сбрасывается при перезапуске Archicad.

### Рабочие области и диалоги

Реестр рабочих областей — `%APPDATA%\NordLabAI\workspaces.jsonl`, дописываемый; читается
с дедупликацией по `id` (последняя запись побеждает). Из палитры доступны: создать,
**переименовать** (`wsRename`), **удалить** (`wsDelete` — убирается только запись,
папка и диалоги остаются на диске) и **инструкции** (`wsInstructions`/`wsSetInstructions`).

Инструкции рабочей области — текст в `<папка>\\.nordlab\\instructions.md` (≤8000 символов),
добавляется в каждый system prompt этой области после режимного промпта. Это договорённости
проекта (термины, имена свойств, формат ответа); они не отменяют read-only режимы, правила
подтверждений и схемы инструментов. Диалог удаляется через `dlgDelete` (кнопка × в списке).

### Журнал прогонов

Каждая выполненная команда Tapir пишется в `<папка области>\.nordlab\journal.jsonl` — одна
строка на команду: `ts`, `dialog`, `command`, `risk`, `paramsHash` (FNV-1a по
канонизированным параметрам), `brief` (человеческая сводка), `status` (`ok`/`error`),
`error`, `count` и до 10 `elements` (GUID из ответа). Пишется из палитры
(`journalAppend`) сразу после вызова; заблокированные в режиме и отклонённые команды
не пишутся.

Чтение — `journalFind` (`status`, `command`, `contains`, `sinceMinutes`, `sinceDays`,
`limit`) и тул модели `history_find` (доступен во всех режимах): «это уже делалось,
вот результат/ошибка и элементы» вместо повторного прогона. **Дедуп**: перед
`write`/`delete` палитра ищет успешный прогон с тем же `paramsHash` за последние
10 минут (та же область) и спрашивает «выполнить ещё раз?» — молча не пропускает.
Ограничение: проект не входит в ключ (журнал живёт в рабочей области), поэтому при
смене проекта в той же области карточка может появиться зря — её можно подтвердить.

Хранение: 30 дней и ~5 МБ на область; при превышении 4 МБ файл компактится
(старое отбрасывается). Проверка чистых функций журнала без Archicad:
`node tools/check_journal.js`.

### Рецепты: готовые цепочки команд

`tools/recipes.json` (в git) — выверенные цепочки под частые задачи: выделить по значению
свойства, найти `propertyId`, прочитать свойства выделения, создать стены, поставить размеры
по осям. В каждом — точные команды, имена полей, переменные между шагами и грабли (значение
строкой, метры, ассоциативные точки). `build.ps1` кладёт файл как `catalog/recipes.json`,
мост — `catalogRecipes()`, тул модели — `recipe_find(query)` (доступен во всех режимах):
сначала рецепт, потом свои шаги. Рецепты проверяются глазами и живым проектом — это не
генерация, а знание.

### Сценарии: переменные и проверка параметров

`call`-шаг с `"as":"found"` складывает в переменные **распакованный** ответ
(`result.addOnCommandResponse`), а не конверт. Обращение к полям — точечное, с индексами:
`{{found.elements}}`, `{{found.count}}`, `{{found.elements[0].elementId.guid}}`.
Если путь недостижим, прогон **останавливается** с сообщением
`unknown variable(s): {{found.nope}} — found: elements, count. Known variables: …`
вместо отправки литерала в Archicad (раньше молча уходила строка `"{{found.elements}}"`,
`ChangeSelectionOfElements` «успешно» выбирал ничего, и это выглядело как загадка).

Перед вызовом параметры проверяются по схеме каталога не только на ключи/обязательность/enum,
но и на **типы** (рекурсивно по массивам и объектам до глубины 4): `propertyCriteria[0].value`
обязан быть строкой, поэтому число `1500` теперь отсекается до Archicad с внятным текстом.

Готовый рецепт поиска (то, что нужно помнить):
`GetElementsByCriteria` → показать `{{found.count}}` / `{{found.elements}}` в логе.
Значения `propertyCriteria[].value` — **строки в метрах**. Без API-выделения и без
redraw/rebuild. Проверки: `node tools/check_scenario_vars.js` и
`node tools/check_unsafe.js`.

Удаление сценария — из палитры «Команды»: кнопка × на карточке, два клика (× → Delete?),
и пакет `scenarios\<id>` переезжает в `<root>\trash\<ГГГГ-ММ-ДД>\scenarios\<id>`
(`nordlab::DeleteScenario`, мост `scenarioDelete`). Ничего не стирается безвозвратно,
операция пишется в `data\tmp\audit.jsonl`. Карточка — `div`, а не `button`: вложенная
кнопка невалидна в HTML и «съедала» клик по крестику.

### Запрещённые команды и обвалы DrawingsAutoUpdater

Единый список: [`tools/unsafe_commands.json`](../tools/unsafe_commands.json).
**Выделение разрешено** (`DeselectAll` + `ChangeSelectionOfElements`) — оно у нас
уже работало. В блоке только то, что модель сама дописывает зря: `Redraw*`,
`RebuildCurrentDatabase`, `HighlightElements`, `FitInWindow`, `ZoomToElements`,
`QuitArchicad`. Задача «таблица» → только чтение; «выдели на плане» → рецепт
selection. ArchiFrame в дампах = корреляция в процессе, не доказанный вызов из
NordLabAI.

После crash с `DrawingsAutoUpdater`: смотри `unsafe_commands.json` / `check_unsafe.js`,
не чини сценарий вслепую. Для проверки без выделения: чтение `GetElementsByCriteria`
(не `smoke_selection.ps1` — он раньше звал selection).

### Вложения в диалог

Скрепка в поле ввода: `NordLab.pickFile({dialog,title})` → `nordlab::PickDocument`
открывает системный диалог Archicad (`GetOpenFileNameW`), проверяет файл тем же
`CheckDocument`, что и `doc_read` (allowlist и лимиты — в `NordLabDocs.cpp`), и копирует
его в `<root>\data\in\attachments\<dialogId|inbox>\<ГГГГММДД-ЧЧММСС>-<имя>`.
Это единственное исключение из правила «`data/in` только для чтения».

Дальше файл едет вместе с сообщением: `send()` вызывает `docStart` (Files API, кэш по
SHA-256), кладёт в историю `{type:'file', file_id}` рядом с текстом и сохраняет список
файлов в записи диалога (`files:[{name,path,bytes,fileId}]`), поэтому при открытии
диалога карточки восстанавливаются. Модель видит документ в том же контексте, что и
вопрос, и сама переключается на `docModel` (`deepseek-flash`). Ограничения MVP: до 5
файлов на сообщение, только при включённом `cloudDocs`, форматы — как у `doc_read`
(pdf, docx, pptx, xlsx/xls, csv, txt, md, json, картинки).


### Инструменты у модели (3 вместо 789)

| Инструмент | Назначение |
|---|---|
| `tapir_list(query, limit)` | поиск по индексу (по имени/описанию), отдаёт «имя — описание (params: да/нет)» |
| `tapir_schema(command)` | точная `inputSchema` + пример, когда модель не уверена в параметрах |
| `tapir(command, params)` | выполнение через `127.0.0.1:19723` |

Так модель не получает 789 описаний в контекст (это десятки тысяч токенов), а подтягивает нужное.

**Язык:** каталог английский, поэтому в описании инструмента и системном промпте —
мини-глоссарий (размер→dimension, оси→grid, слой→layer, выделение→selection…).
Проверено: русский запрос без перевода даёт пустой результат, с переводом — правильные команды.

## M2c: многоязычный поиск по каталогу (реализовано)

Каталог Tapir — английский, но пользователь спрашивает на любом языке. Решение — **локальный
тезаурус + расширение запроса** (никаких эмбеддингов и внешних сервисов):

```
catalog\glossary.json
├─ terms: 86 терминов × en/ru/es/de   (dimension → размер, cota, bemaßung …)
├─ imperatives: глаголы во всех формах (delete → удали, удалите, убери, borrar, löschen …)
└─ stopwords: ru/es/de/en
```

Алгоритм в `toolList` (`app.html`):
1. запрос режется на слова, стоп-слова выбрасываются;
2. слово ищется в тезаурусе напрямую, затем **по общему префиксу 4 символа**
   (для склонений: «удали» → «удалить» → `delete`);
3. к исходным словам добавляются английские канонические — по ним и идёт поиск;
4. скоринг: точное имя 120 / префикс имени 50 / вхождение в имя 22 / вхождение в описание 6.

Проверено (RU/ES/DE/EN): нужная команда попадает в топ-20 во всех случаях —
`GetGridElements` для «включи оси», `DeleteElements` для «удали размеры» / «borrar cotas» /
«Bemaßung löschen».

**Известное ограничение:** порядок в топе не идеален — глагольные префиксы
(`Delete*`, `Show*`) обгоняют точные существительные (`*Dimensions`, `*Grid`).
Для агента это не блокер (он читает 20 строк + описания), но при желании лечится
штрафом за совпадение только по глаголу.

## Интерфейс на 4 языках

`app.html` содержит словарь `I18N` (en/ru/es/de) и `applyI18n()` по атрибутам
`data-i18n` / `data-i18n-ph`. Язык берётся из настроек (`lang`: auto|en|es|de|ru,
`auto` → `navigator.language`). В `settings.html` — селектор языка, в `SYSTEM`-промпте —
требование отвечать на языке пользователя.

**Грабли:** не перезаписывать эти HTML через PowerShell `Get-Content/Set-Content` —
UTF-8 портится в кракозябры (проверено на settings.html). Только файловые инструменты
чтения/записи.

## Фирменный стиль и язык (реализовано)

Взято из `Examples/OpeningMaster` (это тот же NordLab — файлы `NL_*`, GDL-объекты):

| Что | Значение |
|---|---|
| Акцент | `#00a0d1` (голубой NordLab), hover `#007aa3` |
| Фон палитры | `#efefef`, панели `#e6e3de`, карточки `#fff`, границы `#ada9a4` |
| Текст | `#2f2f2f`, вторичный `#777` |
| Кнопка | фон `#e0ddd8`, радиус 2px, активная — белая с акцентной рамкой |
| Логотип | `RFIX/Images/OpeningMaster_28x28.svg` (viewBox `198.76 194.8 157.6 157.6`), встроен inline в шапку, 26×30 |

Переключатель языка — компонент `.lang-switch` / `.lang-btn` (EN/ES/DE/RU) прямо в шапке палитры
«Приложение»: переключение мгновенное и сохраняется в `settings.json` (`lang`).
В Archicad меню и названия пунктов — **английские** (`Application`, `Settings`, `Commands`),
имя аддона в Add-On Manager — `NordLab AI`.

Логотип и палитра — собственные (NordLab), поэтому переиспользование из OpeningMaster корректно.

## Асинхронный транспорт (важно)

Мост вызывается **в UI-потоке Archicad**, поэтому любой блокирующий HTTP замораживает всё приложение
(«долго горит думаю…», AC не отвечает). Решение без DG-таймеров (их в этом DevKit нет):

```
JS  → NordLab.chatStart({id, body})   → C++ сразу возвращает "started"
C++ → std::thread: WinHTTP-запрос      → результат в потокобезопасную очередь (mutex)
JS  → setInterval(120ms): NordLab.pollEvents() → [{"id","ok","status","body"|"error"}]
JS  → resolve Promise по id
```

- То же для `tapirStart({id, envelope})`.
- Поток никогда не трогает `browser` — только очередь; `ExecuteJS` не нужен.
- Пока запрос идёт, палитра жива, а строки инструментов добавляются по мере выполнения —
  пользователь видит ход работы.

### Диагноз трёх ошибок из скриншота

| Симптом | Причина | Исправление |
|---|---|---|
| `TypeError: … reading 'stopwords'` | `expandQuery()` вызывался до загрузки тезауруса (GLOSS = null) | `const g = GLOSS || {}`, предзагрузка индекса перед подписью вызова |
| `WinHttpReceiveResponse failed (12002)` | 12002 = таймаут WinHTTP: системный прокси (WPAD/PAC) перехватывал и `127.0.0.1`, и `api.deepseek.com` | транспорт переведён на **прямое соединение** (`WINHTTP_ACCESS_TYPE_NO_PROXY`) |
| «Archicad завис», ничего не понятно | запросы выполнялись синхронно в UI-потоке | фон-поток + опрос `pollEvents()` |

## UI сообщений

Каждое сообщение (включая строки инструментов) имеет штамп времени `HH:MM`
(`toLocaleTimeString`) и кнопку копирования `⧉` — копирует весь текст сообщения через
`document.execCommand('copy')` с временным textarea (Clipboard API в CEF требует разрешений,
поэтому не используется); при успехе кнопка показывает `✓`.

### Все вызовы моста — Promise (проверять каждый!)

`RegisterAsynchJSObject` отдаёт **каждую** функцию как Promise, включая `pollEvents()`.
Отсюда реальный баг: `JSON.parse(NordLab.pollEvents())` получал `[object Promise]`, падал в
`try/catch` и молча ничего не делал — результат запроса никогда не доставлялся, а в чате
навсегда оставалось «думаю…». Лечение: `await NordLab.pollEvents()` + защита от реентера
(флаг `pumping`).

Аудит всех вызовов (актуальный список в `app.html`): `settingsLoad`, `settingsSave`, `catalogIndex`,
`catalogGlossary`, `catalogLabels`, `catalogCommand`, `fsList`, `pickFile`, `ping`, `pollEvents` — все через `await`;
`chatStart` / `tapirStart` — намеренно fire-and-forget (результат приходит через `pollEvents`).

Правило: если функция моста вызывается без `await`, её результат — Promise, а не данные.

### Тело запроса — только base64 (иначе портится)

Мост отдаёт странице **одну строку**. Если вкладывать в неё JSON-строку с телом запроса,
приходится вручную разэкранировать — и на этом тела ломались: провайдер получал битый JSON,
а страница показывала `bad JSON from provider`.

Протокол теперь:

```
JS : wire = { id, bodyB64: btoa(TextEncoder(body)) }        → NordLab.chatStart(JSON(wire))
C++: GetJsonString(raw,"id") + Base64Decode(GetJsonString(raw,"bodyB64"))
```

- То же для Tapir: ключ `envB64`.
- Проверка round-trip (Cyrillic + кавычки + обратный слэш): `python tools/check_b64.py` → `round-trip exact: True`.
- В `chatRaw` ошибка теперь печатает первые 140 символов ответа — видно, что именно вернул провайдер.

### Чтение тела ответа: не терять чанки

`WinHttpQueryDataAvailable` нужно спрашивать **заново после каждого вычитанного чанка**.
Первая версия цикла выглядела так:

```cpp
do { ... while (available > 0) { read; available -= read; } } while (available > 0);
```

после внутреннего цикла `available` уже 0 → внешний цикл выходил, и тело обрезалось.
Ответ DeepSeek — валидный JSON, но укороченный, поэтому страница сообщала
`bad JSON from provider`, хотя в сообщении об ошибке был виден нормальный JSON. Теперь:

```cpp
for (;;) { query(&available); if (available == 0) break; while (available > 0) { read; } }
```

## Язык ответов модели

Системный промпт формируется `systemPrompt(mode)` и заканчивается жёсткой директивой:

> reply in Russian. This applies to every sentence you write, including short progress notes
> between tool calls. Do not switch to English unless the user writes in English.
> Keep tool names and JSON field names unchanged.

Название языка берётся из `LANG_NAME` по текущему `LANG` (ru/es/de/en). Без такой директивы
модель отвечала по-английски в режиме Agent, потому что весь промпт и описания инструментов —
английские.

## Состояние «занято» и кнопка «Стоп»

Пока идёт ход:
- кнопка «Отправить» **disabled** (`setBusy(true)`), Enter не отправляет (`currentTurn != null`);
- рядом появляется красная кнопка **⏹ Стоп** (`data-i18n="stop"`: Стоп / Stop / Detener / Stopp);
- нажатие → `abortTurn(turn)`: флаг `turn.aborted = true` **и** немедленное разрешение всех
  ожидающих промисов этого хода (`resolve({ok:false,aborted:true})`) — цикл агента не ждёт провайдера;
- цикл проверяет `turn.aborted` перед каждой итерацией, после `chatRaw` и перед каждым вызовом
  инструмента → в чат добавляется `⏹ Стоп` и работа прекращается;
- `finally` снимает занятость и обнуляет `currentTurn`.

Ограничение: сам HTTP-запрос к провайдеру отменить нельзя (WinHTTP не даёт чистого abort) —
он доработает в фоне, страница просто перестаёт его ждать. Токены за этот один запрос могут
быть списаны, но никаких дальнейших шагов и команд Tapir уже не будет.

### Бюджет итераций агентского цикла

`maxIter` один для всех режимов: **50 шагов**. Раньше было Ask = 8, Plan = 25, Agent = 20 — этого
не хватало: поиск плюс чтение схем и несколько вызовов съедали половину бюджета, и задача
обрывалась на середине. Остановить длинный ход можно кнопкой «Стоп». Ask держит несколько
итераций с тех пор, как ему разрешили читать проект и интернет: одного обмена не хватало даже
на пару «запрос → ответ».

Первая версия ставила `Ask ? 1 : 8` по условию `mode === 'Agent' ? 8 : 1`, то есть в режиме
«План» было **одна** итерация: модель вызывала два `tapir_list`, результаты возвращались в
историю и… цикл заканчивался. Со стороны это выглядело как «модель подумала и замолчала».

Дополнительно: если бюджет исчерпан, в чат пишется `t('limit')`
(«Достигнут лимит шагов. Напишите «продолжай»…») — молчание вместо сообщения было вторым
дефектом того же места.

## Режим «Спросить» (Ask) — реализовано

Ask отвечает на вопросы, а не планирует и не меняет модель. Контракт режима:

| Что можно | Что нельзя |
|---|---|
| Читать проект: `tapir_list` / `tapir_schema` / `tapir` с read-only командами (`Get*`, `Resolve*`, `Find*`…) | Любые пишущие команды Tapir — жёсткий фильтр в коде, как в Plan |
| Искать в интернете: `web_search` | `plan_write` — инструмент в Ask не передаётся вовсе, а вызов всё равно блокируется |
| Отвечать по существу, опираясь на прочитанное | Команды, ждущие действия пользователя (`GetElementFromUser`, `Pick*`, `Show*`, `QuitArchicad`) — они бы подвесили панель |
| | Предлагать план шагами: на просьбу что-то изменить Ask отвечает, что режим read-only, и отправляет в Plan/Agent |

Инструменты Ask получает (`body.tools = TOOLS`), но без `PLAN_WRITE_TOOL`; на запрос изменения
модели отвечает отказ + указание на Plan или Agent.

## Режим «План» (реализовано)

План — единственный артефакт, который модель может записать в этом режиме.

| Часть | Как устроено |
|---|---|
| Хранение | `%APPDATA%\NordLabAI\plan.json` (`{steps:[{title,detail}], updatedAt}`), мост `planLoad` / `planSave` |
| Запись модели | инструмент `plan_write {steps:[{title, detail?}]}` (до 20 шагов), полная замена плана |
| Показ | правая панель, блок «План»: нумерованные шаги + деталь; кнопка **＋** у шага дописывает его в поле ввода («в диалог»); план дублируется в чат |
| Запуск | кнопка **Реализовать / Build**: переключает режим на Агента, кладёт в ввод `Implement the plan step by step…` + текст плана и вызывает `send()` |
| Исследование | в Plan-режиме доступны `tapir_list` / `tapir_schema` / `tapir` — можно читать проект |
| Защита | **жёсткий фильтр в коде** (одинаковый для Ask и Plan): в этих режимах команды, начинающиеся с `Create|Delete|Modify|Set|Move|Rotate|Copy|Mirror|Elevate|Distribute|Merge|Trim|Split|Change|Activate|Reindex|Consolidate|Update|Purge|Remove|Add|Import|Save|Open|Close|New|Rename|Publish|Print`, не выполняются и возвращают `blocked in <режим> mode (read-only)` |

Почему фильтр в коде, а не в промпте: модель может «передумать», а песочница должна держать.

**Не сделано:** поиск в интернете (нужен внешний поисковый API; в аддоне пока только HTTP к DeepSeek и Tapir).
Кандидаты — собственный `web_get` через WinHTTP с allowlist домена, либо MCP-сервер поиска.

## Рабочие области и история диалогов (реализовано)

Модель хранения:

```
%APPDATA%\NordLabAI\workspaces.jsonl        реестр: одна строка = {"id","name","path"}
<workspace>\.nordlab\dialogs\<dlg-id>.jsonl история диалога:
     1-я строка      {"type":"meta","title":"…","createdAt":"…"}
     далее по строке {"type":"msg","role":"user|assistant|tool","content":"…","tool_calls":…,"ts":"HH:MM"}
```

- Мост: `wsList`, `wsCreate`, `dlgList`, `dlgCreate`, `dlgLoad`, `dlgAppend`, `dlgDelete`
  (`dlgAppend` принимает сообщение в base64 — `msgB64`).
- **Запись только внутрь рабочей области**: все файлы аддона для истории лежат в
  `<ws>/.nordlab/dialogs/`; идентификаторы проверяются на `[A-Za-z0-9_-]` (никаких `..`
  и разделителей), а путь берётся из реестра, а не из страницы. Других мест записи у плагина нет
  (кроме `%APPDATA%\NordLabAI` для настроек/плана/реестра).
- Левая панель: «Рабочие области» + кнопка **＋** (имя вводится прямо в списке), внутри
  активной области — список диалогов (заголовок + число сообщений) и **＋ Новый диалог**.
- Все сообщения (user / assistant / tool) пишутся в файл сразу через `persist()`;
  при открытии диалога история читается назад и восстанавливается и в UI, и в массив `history`
  (модель продолжает с того же места).
- Если диалог не выбран, он создаётся автоматически при первом сообщении (заголовок = первые 40 символов).

**Грабли:** `CreateDialog` — макрос Windows (`CreateDialogW`), объявление нашей функции с таким
именем ломало сборку. Внутренние функции не должны называться как Win32 API.

## Порядок в левой панели и лимиты

- **Дубли рабочих областей.** `＋` обрабатывал и `Enter`, и `blur` → два вызова `wsCreate`
  на одно имя, в реестре появлялись две записи с тем же путём, а в панели — два одинаковых
  блока с диалогами. Лечение: флаг `committed` в обработчике + дедупликация по пути при рендере.
- **Заголовки диалогов** были «Dialog» / «New dialog»: теперь при первом сообщении диалог
  автоматически переименовывается в первые 48 символов сообщения (`maybeRetitle`), а кнопка **✎**
  правит имя вручную.
- **Внешний вид**: заголовок диалога обрезается с многоточием, счётчик сообщений приглушён
  и выровнен вправо, карандаш появляется только при наведении — как в DSH.
- **Переполнение текста в пузыре.** `white-space:pre-wrap` без переноса длинных токенов пускал
  URL и JSON за границу пузыря. Лечение: `overflow-wrap:anywhere` + `word-break:break-word` +
  `min-width:0` на `.msg` (и на `.msg .body`), плюс `min-width:0` у `section.center`.
  Отдельно `.msg .body a` и `code` тоже переносятся.
- **Разметка ответа.** Модель отвечает в Markdown, поэтому `.body` заполняется через `renderRich`,
  а не `textContent`: экранирование `& < > " '`, затем `**жирный**`, `` `код` ``, ссылки
  `[текст](url)`. Ссылка рисуется как `<a data-url>`; клик **копирует URL** в буфер, потому что
  настоящий переход заменил бы страницу панели внутри CEF. Кнопка копирования по-прежнему отдаёт
  исходный текст сообщения.
- **Лимит шагов**: **Ask = 8**, **Plan = 25**, **Agent = 20** (было 12/8 — пользователю
  надоело писать «продолжай»).

## Кодировка HTML-ресурсов (ещё раз)

`Set-Content` в PowerShell превращает `Русский` в `Р СѓСЃСЃРєРёР№`, а `Español` в `EspaГ±ol`.
Правило: HTML-ресурсы править только файловыми инструментами (write/edit), либо отдельным
Python-скриптом, который читает и пишет UTF-8 явно. Готовые скрипты:
`tools/fix_settings_utf8.py`, `tools/fix_lang_options.py`.

## Веб-поиск (Brave Search) — реализовано

Инструмент `web_search {query}` доступен в режимах **Ask**, **План** и **Агент**.

```
JS  → NordLab.webStart({id, qB64: encodeURIComponent(query)})
C++ → чтение braveKey из settings.json (Brave требует GET + свой заголовок)
      GET https://api.search.brave.com/res/v1/web/search?count=5&extra_snippets=true&q=<encoded>
      X-Subscription-Token: <braveKey>
JS  → первые 5 результатов: "1. заголовок / URL / сниппет"
```

- HTTP-слой обобщён: `HttpDo(verb, url, headers, body, timeout)` + обёртки `PostJson` и
  `HttpGetWithHeader` (последняя появилась ради Brave).
- Ошибки понятные: `Brave Search key is not set (Settings -> Brave Search API key)`.
- Ключ проверен с этой машины: `HTTP 200`, выдача релевантная (Graphisoft Community).

**Грабли:** `Set-Content` в PowerShell портит UTF-8 (`вЂ”`, `вЂ¦`) в этих HTML-файлах —
чинили `tools/fix_settings_utf8.py`. Правки HTML делать только файловыми инструментами.

## Подтверждение опасных действий (Agent)

Цепочка для команд, имя которых попадает под
`^(Delete|Create|Modify|Set|Move|Rotate|Copy|Mirror|Elevate|Distribute|Merge|Trim|Split|Change|Activate|Update|Remove|Import|Publish|Reindex|Consolidate|Purge|Add)`:

1. **Предпросмотр.** Если у команды в схеме есть `dryRun`, она вызывается с `dryRun: true`,
   результат сворачивается в строку «N — элемент(ов) будет удалено» / «N — затронуто».
2. **Карточка подтверждения** прямо в чате: заголовок с именем команды, параметры, предпросмотр
   и кнопки **Выполнить** / **Отмена**.
3. **Отмена** → инструменту возвращается `rejected by user`, ход помечается прерванным
   (`turn.aborted = true`) — дальнейшие шаги и команды не выполняются.
4. **Кнопка «Стоп»** тоже считается отменой: карточка следит за `currentTurn.aborted`.
5. Читающие команды (`Get*`, `Resolve*`) проходят без вопросов.

## Предвалидация параметров (вместо «сырых» ошибок Tapir)

Модель периодически присылала неверные имена полей, например `GetElementsByType {"types": [...]}`
вместо `elementType`, и получала от Archicad невнятное
`additionalProperties … '#/types'`.

Теперь перед вызовом выполняется проверка **по схеме, которая уже лежит в каталоге**:

| Проверка | Сообщение модели |
|---|---|
| лишние ключи (при `additionalProperties:false`) | `unknown parameter(s): types. Allowed: elementType, filters, databases` |
| отсутствующие обязательные | `missing required parameter(s): elements` |
| значение вне `enum` | `invalid value for "elementType": "Brick". Allowed: Wall, Column, Beam, …` |

Проверка кеширует схемы (`SCHEMA_CACHE`), работает офлайн и не требует обращения к Archicad.
Отладочный скрипт: `python tools/check_validation.py`.

## Переименование диалога

У каждого диалога в левой панели есть кнопка **✎**: имя правится на месте, Enter сохраняет,
Esc отменяет. Мост `dlgRename` переписывает только мета-строку `.jsonl`;
сообщения не трогаются.

## Ресурсы и MDID

- `RFIX/<Addon>Fix.grc` — `'MDID' 32500 "Add-On Identifier" { <developerId> <localId> }`
- `'DATA' 100` — встраивание HTML-файла в `.apx`
- `RINT/<Addon>.grc` — диалоговый ресурс (палитра + браузер)
- `RFIX.win/<Addon>.rc2` — Windows-специфика
- Компиляция ресурсов: `CompileResources.py` (запускается CMake-ом), затем `.res` линкуется в `.apx`

## Сборка

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -T v142
cmake --build build --config Release
# результат: build/Release/NordLabAI.apx
```

**Критично:** DevKit 27 требует toolset **v142** (VS2019). На v143 `GSRoot/Definitions.hpp`
выдаёт `#error "VC++ 2019 v142 toolset is required"`. У нас v142 установлен
(`14.29.30133`, есть `Microsoft.VCToolsVersion.v142.default.txt`), поэтому обязательны
`-T v142` и чистая папка `build` — смена toolset не подхватывается в существующем кэше.

Особенности:
- `/WX` в примерах заменён на `/W3` — иначе сборка падает на предупреждениях.
- `AC_API_DEVKIT_DIR` по умолчанию указывает на установленный ADK 27.6003.
- Экспорт функций для Windows: `/export:GetExportedFuncAddrs,@1 /export:SetImportedFuncAddrs,@2`.

Проверено на M0: `NordLabAI.apx` ≈ 247 КБ, `DeveloperID` и `MDID` присутствуют
в бинарнике (смещения 1653 и 1737).

### Грабли сборки (проверено на практике)

1. **Toolset.** DevKit 27 требует v142. На v143 — `#error` из `GSRoot/Definitions.hpp`.
   Нужен `-T v142` **и чистая** папка `build`: смена toolset в существующем кэше не подхватывается.
2. **Правка HTML не пересобирает ресурсы.** Достаточно поменять `RFIX/*.html` — CMake не увидит
   изменения, и в `.apx` останется старая страница (проверяли: в бинарнике был старый HTML).
   Лечится добавлением `RFIX/*.html` в `file (GLOB AddOnResourceFiles ...)`.
   Симптом: палитра показывает старый интерфейс после «успешной» сборки.
3. **`.apx` может быть занят** во время пересборки (Archicad запущен, антивирус индексирует) —
   `Remove-Item build` падает с «used by another process». Закрыть Archicad и повторить.
4. **Новый `.cpp` не попадает в проект.** `file (GLOB ...)` вычисляется на этапе конфигурации:
   добавили файл — получили `LNK2019: unresolved external symbol`. Лечится `CONFIGURE_DEPENDS`
   в GLOB-ах (сделано) или пересозданием папки `build`.
4. **Проверка содержимого** вместо доверия логу: искать в `.apx` свои строки по смещению
   (`UTF8 'Старт'` и т.п.). Лог «Compiling resources...» может отсутствовать, а сборка при этом
   «успешна» — со старым ресурсом.

## Установка и отладка

- Аддоны лежат в `C:\Program Files\Graphisoft\Archicad 27\Add-Ons\` (там же штатные) или
  `…\Расширения Archicad\<Вендор>\`.
- Заменить `.apx` у запущенного Archicad **нельзя** — файл занят, нужен перезапуск AC.
- Отладка: Attach to Process в VS → `ARCHICAD.exe`.
- Добавить вручную: Options → Add-On Manager → Edit List of Available Add-Ons → Add.

## Инсталлятор (выводы)

- Graphisoft для ADK использует **NSIS** (`Uninstall.exe` содержит `Nullsoft.NSIS`).
- Tapir использует **PyInstaller** (кастомное Python-приложение, само находит установленные AC).
- Наш выбор — **Inno Setup 6.7**: `WizardStyle=modern` (с 6.0), тёмная тема и кастомные стили с **6.6**,
  бесплатно, RU-локализация, uninstaller, `iscc` для CI.
- Требования к нашему установщику: admin, поиск версий Archicad, проверка «AC запущен»,
  запись в Add/Remove Programs, тихий режим, подпись Authenticode.

## Альтернатива: Tapir (для сравнения)

Tapir работает поверх HTTP на `127.0.0.1:19723` и даёт ~789 команд. Для UI-палитры у него есть
`ShowScriptUI` (HTML в палитре, но мост всего из 4 функций: `SubmitResult`, `ClosePalette`,
`ReportContentHeight`, `NotifyPageLoaded`; CORS на его HTTP закрыт).
**Свой аддон сильнее:** любой JS-мост, push через `ExecuteJS`, прямой доступ к ACAPI, никакого CORS.

## Ф0: единая папка и права (2026-11-23, реализовано)

Решение: одна папка (`root`), настраивается в «Настройках»; по умолчанию `Documents\NordLabAI`.
Внутри: `scenarios\`, `data\in\` (только чтение), `data\out\`, `data\tmp\`, `trash\`.

- `NordLabSettings`: `RootDir()` / `DefaultRootDir()`; `GetJsonBool` / `GetJsonInt` для настроек.
  Корень по умолчанию — известная папка Documents (`SHGetFolderPathW(CSIDL_PERSONAL)`) с
  fallback на `%USERPROFILE%\Documents` (папка может быть перенаправлена в OneDrive).
- `NordLabFiles`: `EnsureRoot`, `ListDir`, `MakeDir`, `TrashEntry`, `WriteCsv`, `OpenFolder`,
  `ExportSettings`, `ImportSettings`, `SelfTest`.
- Права: чтение — весь root; запись — `scenarios\`, `data\out\`, `data\tmp\`, `trash\`;
  `data\in\` только чтение; удаление — только `move` в `trash\<YYYY-MM-DD>\<относительный путь>`
  (при коллизии — суффикс `.1`, `.2`).
- Path guard: принимаются только относительные пути; запрещены `..`, абсолютные пути, диски,
  `:` в компонентах; путь канонизируется `weakly_canonical`, затем проверяется префикс корня
  (без учёта регистра) — симлинк наружу отсекается.
- `WriteCsv`: только `data/out` или `data/tmp`, только `.csv`; BOM (`EF BB BF`) добавляется по
  настройке `csvBom`; текст CSV приходит готовым, разделитель задаёт `csvDelimiter`.
- Аудит: `data\tmp\audit.jsonl` — `{ts, op, path, detail}` для mkdir/trash/csvWrite/selfTest/
  settingsImport/settingsExport.
- Мост (регистрируется во всех палитрах): `dataRoot`, `dataEnsure`, `dataList`, `dataMkdir`,
  `dataTrash`, `dataSelfTest`, `csvWrite`, `openFolder`, `settingsExport`, `settingsImport`.
  Новые настройки: `rootDir`, `cloudDocs`, `docModel`, `csvDelimiter`, `csvBom`, `cacheTtlDays`.
- `settings.html`: блоки **Folders** (root + Check/Open/Open in/out/scenarios + Run self-test) и
  **Documents** (тумблер облака, модель документов, CSV, кэш); стартовая папка `%APPDATA%`
  осталась служебной (settings/plan/реестр диалогов).
- Рабочие области по умолчанию вынесены из корня: `Documents\NordLabAI Workspaces\<имя>` —
  иначе их `.nordlab\dialogs` попадали бы в папку, доступную ИИ.
- Self-test (10 проверок: корень, CSV, листинг, отказ записи в `data/in`, `..`, абсолютный путь,
  mkdir, перемещение в trash) прогнан отдельным бинарником на временном `APPDATA`:
  **10/10**, BOM на месте, файлы ушли в `trash\2026-11-23\data\tmp\...`.
- Сборка `tools\build.ps1` — OK (620 032 байта), обновлённый `settings.html` внутри ресурсов.
- Осталось: живая проверка в Archicad 27 (перезапуск, палитра «Настройки» → Check/self-test),
  затем этап 1 (ИИ-документы).

## Ф1: ИИ-документы (2026-11-23, реализовано)

- API DeepSeek: `POST {url}/files` (multipart, `purpose` **до** `file`, `expires_after[anchor]`
  + `expires_after[seconds]`), `GET/DELETE {url}/files/{id}`, `POST {url}/v1/tools/ocr`.
- `src/NordLabHttp.cpp`: `PostMultipart` — стриминг файла через `WinHttpWriteData`
  (Content-Length считается заранее), а также `HttpGet`/`HttpDelete`.
- `src/NordLabDocs.cpp`: `ReadDocument` (гейты `provider==deepseek` и `cloudDocs`, allowlist
  расширений, лимиты 100/32/64 MiB по типу, SHA-256 через BCrypt, кэш
  `data\tmp\docs-cache.jsonl` с TTL `cacheTtlDays` 1–30 дней), `OcrDocument` (диапазон страниц,
  не более 20k символов на страницу и 200k суммарно), `DocInfo`, `DocCleanup`, `DocsStatus`.
- Асинхронность: `StartDocRead`/`StartDocOcr` в `NordLabAsync` (воркер + `pollEvents`),
  мост `docStart`/`docOcrStart` — загрузка/парсинг не блокируют Archicad.
- `app.html`: инструменты `docs_list`, `doc_read`, `doc_ocr`, `doc_info`, `doc_cleanup`,
  `csv_write`, `data_mkdir`, `data_trash`; карточка документа; document-блок
  `{"type":"file","file_id":...}` добавляется user-сообщением **после** всех tool-результатов
  текущего ответа. `doc_cleanup`/`csv_write`/`data_mkdir`/`data_trash` — только Agent,
  Plan/Ask остаются read-only. При наличии документа запрос идёт на `docModel`
  (`deepseek-flash`), иначе — на основной модели.
- CSV: JS собирает строки с экранированием и `csvDelimiter`; BOM добавляет C++ по `csvBom`.
- Проверено на mock-сервере (без реального ключа): multipart `purpose`→`file`, кэш
  (повторный `doc_read` — `cached:true`, второго `/files` нет), OCR с диапазоном страниц,
  `docInfo`/`docCleanup`, гейты «тумблер выключен» / «провайдер не DeepSeek». Сборка OK
  (`plugins\NordLabAI.apx`, 734 720 байт). Осталось: живой ключ DeepSeek и Archicad 27,
  затем Ф2 (палитра сценария).

## Ф2: палитра сценария и режим «Создать» (2026-11-24, реализовано)

- `src/NordLabScenarios.cpp`: пакет `<root>\scenarios\<id>\scenario.json` (+ `ui.html`,
  `README.md`), версии в `versions\<epoch>\` при Save, значения в
  `data\tmp\values\<id>.json` по `projectKey` (путь/GUID проекта), кэш контекста в
  `data\tmp\contexts\<id>.json`; список, чтение/запись, минимальный контекст.
- Палитра: `GDLG 32503` + `DATA 103` (`scenario.html`), **8 GUID-слотов**, окна ленивые;
  `NordLabScenarioPalette` открывает сценарий в своём слоте, грузит кастомный `ui.html` или
  универсальный шаблон, мост `NordLabScenario` (`context/submit/dryRun/run/cancel/close/reload/
  poll/save`), очередь событий; `Save` в палитре делает снимок версии.
- `scenario.html`: автоформа по схеме (`text/number/int/length/bool/enum/story/layer/attribute/
  file`), живые списки (этажи/слои/файлы) из контекста, пресеты (`compact`/`comfortable`,
  две колонки, accent, showHelp/showPreview), валидация, Dry-run/Run/Stop/Save/Reload/Close,
  лог событий, баннер черновика, бейдж AI.
- Режим **«Создать»** в `app.html`: промпт сценариста, панель «Сценарий» справа, кнопка
  «Из диалога», инструменты `scenario_write`, `scenario_ui_write`, `scenario_preview`,
  `scenario_save`, `scenario_test`; изменяющие Tapir-команды в Create заблокированы (как в
  Plan), dry-run разрешён.
- Исполнение MVP в `app.html`: `resolve` Story/Layer/Attribute и `call` с подстановкой
  `{{переменные}}`, валидация параметров по каталогу до вызова; Dry-run использует Tapir
  `dryRun` там, где он есть; показывается число undo-шагов (каждая изменяющая команда Tapir —
  отдельный undo-scope); `expect`/`foreach` пока только логируются/не поддерживаются.
- Палитра «Команды»: список из `scenarioList` с бейджами draft/saved/AI/effects, клик открывает
  сценарий через `scenarioOpen` (кэш контекста, если он есть).
- Проверено: отдельный harness C++ хранилища — write/read/list/ui/save/versions/values/context/
  minimal context (все ок); сборка `plugins\NordLabAI.apx` 920 064 байт; JS app/scenario/commands
  — синтаксис OK. Осталось: живой прогон в Archicad (создать сценарий, открыть палитру,
  Dry-run/Run, Save, открыть из «Команд»). Ограничения: запуск требует открытой палитры
  «Приложение» (C++-исполнитель — позже), `foreach`/`expect` и списки атрибутов — Ф3.

## Ф3: ИИ-шаги Excel → CSV (2026-11-24, частично)

- Решение заказчика: **PDF/OCR в сценариях пока не делаем**, достаточно чтения Excel и записи
  CSV. `doc_ocr`/PDF-инструменты остаются в чате, но в сценарии не задействованы.
- Новые операции DSL: `{"op":"ai.extractTable","file":"{{file}}","as":"rows","prompt":"..."}`
  и `{"op":"csv.write","path":"data/out/x.csv","rows":"{{rows}}"}`.
- `ai.extractTable`: `readDocRaw` (асинхронный `docStart`, Excel → Files API `user_data`) →
  `aiExtractRows` (chat-запрос с document-блоком на `docModel`, системный промпт «только JSON
  array of arrays») → `parseRowsJson` (снимает ```-обёртку, понимает `{rows:[...]}` и массив
  объектов). Ошибки облака/ключа/JSON возвращаются событием `error`.
- `csv.write`: `writeCsvRows` собирает CSV с `csvDelimiter`, C++ добавляет BOM; только
  `data/out`/`data/tmp`, только `.csv`.
- Dry-run сценария: AI и запись CSV пропускаются с логом «would read/write …», чтобы не тратить
  токены и не писать файлы.
- Проверено Node-тестом исполнителя: Excel→CSV (2 шага), dry-run без вызовов, парсинг
  fenced/object JSON — 14/14. Сборка и живой прогон — после перезапуска AC.
- Ограничения: `aiSteps` в манифесте нужен для бейджа AI (иначе предупреждение в логе);
  Excel читается через облако (тумблер + ключ); PDF отложен; `foreach`/`expect` — позже.
- UI-кит: `RFIX/nordlab-ui.css` (ресурс `DATA 104`) — компактный Archicad-style набор
  (`nl-header/card/field/input/btn/badge/log/table`); C++ `InjectKitCss` вставляет его в `<head>`
  и для шаблона `scenario.html`, и для кастомного `ui.html` (свои стили страницы идут после и
  переопределяют кит). `scenario.html` переведён на кит; документация и пример кастомной
  страницы — `docs/ui-kit.md`, скриншот — `docs/ui-preview.png`. Сборка 920 064 байт, JS OK.

## Редизайн Application-палитры (2026-11-24)

Скриншот: `docs/app-preview.png`.

- Шапка 46 px: логотип, название, статус-точка моста, иконки Settings / Commands / Files /
  «сценарий из диалога», выбор языка (select), тоггл панели. Больше нет четырёх текстовых
  кнопок языка, бейджа режима и подписи «мост».
- Левая колонка 220 px, спокойные рабочие области и диалоги; активный диалог — белая карточка.
- Чат: контент с отступами `clamp(18px,4vw,42px)`, сообщения ограничены 720 px, крупнее
  типографика (13 px), мягкие карточки; тул-строки — тонкая полоса с акцентной линией.
- Композер: сегментированный переключатель режимов, большое поле, круглая кнопка отправки,
  отдельная Stop; всё в колонке 760 px.
- Правая панель **свёрнута по умолчанию** (270 px), «Context»: план/сценарий/файлы показываются
  только когда они есть; у плана есть «×» очистки. Убраны постоянные карточки Start/MCP/
  AI-rendering/Browser.
- Старый план больше не «горит»: `plan.json` помнит `dialogId`; план показывается только если
  он принадлежит текущему диалогу (или в режиме Plan для старых планов без `dialogId`), а панель
  по умолчанию закрыта. `planClear` стирает план.
- Мост `NordLab.showPalette('settings'|'commands'|'application')` открывает нужную палитру из
  иконок шапки.
- Иконки — **Lucide** (ISC), инлайн-SVG-спрайт в `app.html`: settings, layout-grid, folder,
  sparkles, panel-right, send, square, x, plus, pencil, copy, check, file-text. Без CDN и
  внешних шрифтов.
- Локализация меню по языку Archicad: в `CheckEnvironment` читается `serverInfo.language`
  (`RUS`, `GER`/`DEU`, `ESP`/`SPA`, иначе `EN`); `NordLabLocalization::ApplyMenuTexts` меняет
  три пункта меню через `ACAPI_MenuItem_SetMenuItemText`, а также локализует имя/описание
  аддона и заголовки палитр. Язык веб-интерфейса по-прежнему выбирается в «Настройках»;
  неподдерживаемый язык Archicad → английское меню. В CMake добавлен `/utf-8` для русских
  строковых литералов (и `/wd4828` для варнингов заголовков DevKit).
