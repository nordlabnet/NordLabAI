# Состояние проекта NordLabAI

Обновлено: **6 декабря 2026**, ветка `claude/project-thread-n0jp5u` (от `arch/v2`).
Предыдущие версии документа: `docs/archive/PROJECT_STATE-2026-12-01.md`,
`docs/archive/PROJECT_STATE-2026-11-23.md`. Сайт каталога: `docs/site-state.md`.

Здесь описано, **что сейчас есть в коде, что собрано, что проверено и что осталось**. Где написано
«проверено», проверка действительно выполнялась; всё остальное помечено как непроверенное.

---

## 1. Что это

NordLabAI — C++ add-on для Archicad 27–30 (Windows) с HTML-палитрами внутри (CEF). Пользователь
пишет задачу словами, ИИ подбирает команды Archicad, выполняет их в открытом проекте и показывает
результат.

С ИИ можно работать двумя путями:

1. **Чат в палитре NordLabAI** с ключом любого OpenAI-совместимого провайдера (DeepSeek по
   умолчанию). Плагин сам ходит к модели.
2. **Из внешней программы с ИИ через MCP**: Claude Desktop по подписке, Claude Code, Cursor,
   VS Code, Windsurf, LM Studio. Модель работает в этой программе и вызывает Archicad через
   локальный MCP-сервер NordLab; плагин к моделям не обращается.

Что умеет продукт:

- **Чат** в четырёх режимах: Спросить / План / Создать / Агент, до 50 шагов на ход.
- **Каталог 832 команд Archicad** со схемами входа и выхода и подписями RU/EN/ES/DE.
- **Сценарии**: повторяемые операции с параметрами и своей палитрой, пакеты `.nlscenario`.
- **Документы**: PDF, Excel, Word, PowerPoint, картинки; таблицы в CSV.
- **Журнал, рецепты, рабочие области**, инструкции области (`.nordlab\instructions.md`).
- **Справка** внутри Archicad на четырёх языках.

**Движок команд** — MIT-код Tapir (Enzyme APD), **вкомпилированный** в плагин (`vendor/tapir`,
Tapir 2.1.0 `aa488ea`). Команды регистрируются в JSON API Archicad под namespace
`NordLabCommand`; отдельный Tapir ставить не нужно. Регистрация генерируется
(`tools/gen_tapir_engine.py`): 832 команды из 836, четыре открывают собственные окна Tapir и
исключены (`tools/engine_exclude.json`).

---

## 2. Что сделано с 1 декабря

| Что | Где | Коммит |
|---|---|---|
| MCP-сервер NordLab: 7 инструментов, проверка параметров по схеме, блок-лист, подтверждения для удаления, Teamwork и файлов, общий журнал | `mcp/server/*.js`, `mcp/test/test.js` (18 проверок) | 6899ef9 |
| Сверка с upstream Tapir и официальным Tapir MCP | `docs/review-tapir-2026-12-04.md` | 1d089e0 |
| Движок → Tapir 2.1.0, генерируемая регистрация, каталог = движок, длинные ответы — правильный JSON | `vendor/tapir`, `src/NordLabTapirEngine.cpp`, `tools/gen_tapir_engine.py`, `tools/check_engine_catalog.py`, `mcp/server/compact.js` | 8d3bed3 |
| Скрипт среды сборки 27–30 (VS v142+v143, CMake, Python, Node, Git, .NET, WiX 5.0.2, DevKit'ы), без winget | `tools/setup-build-env.ps1` | 7a4af01…d390906 |
| AC28 линкуется с отложенной загрузкой MEPAPI (правка движка №4) | `vendor/tapir/Sources/MEPCommands.cpp`, `CMakeLists.txt` | d066686 |
| Настройки → «Где работает ИИ»: Claude по подписке / свой ключ / другая программа / пока не знаю; кнопка «Подключить к Claude»; готовые настройки MCP для пяти программ | `RFIX/settings.html`, `RFIX/app.html`, `src/NordLabPalette.cpp` (`connectClaude`, `mcpPaths`) | dbc9bbd, 40ea44d |
| Установщик кладёт `NordLabAI.mcpb` и `mcp\server`; Node.js **не** поставляется | `tools/build-installer.ps1`, `tools/build-all.ps1` | 40ea44d, 25d5385 |
| Инструкция для ИИ: «прочитай и подключи NordLab» | `docs/ai-setup.md` (ставится в `<установка>\docs`) | 25d5385 |
| `archicad_status` предупреждает о Node.js старше 22 | `mcp/server/index.js` | 25d5385 |
| Регистрация в Archicad: проверка «RC» с учётом регистра, поиск локализованной папки расширений | `installer/Register-AddOn.ps1` | af374b5 |
| Ревизия: тесты на чистом клоне, GitHub Actions, удалены разовые заплатки и личные пути, README и документы обновлены, версия 1.2.0 | `tools/test_all.py --source`, `.github/workflows/checks.yml` | эта ревизия |

---

## 3. Сборка: что лежит на машине сборки

Машина: Windows Server, `C:\Work\NordLabAI`, DevKit'ы 27.6003 / 28.4001 / 29.3001 / 30.3000 в
`C:\Program Files\Graphisoft`. Сборка 6.12.2026:

| Archicad | Файл | Размер, байт | Toolset | Проверено вживую |
|---|---|---|---|---|
| 27 | `dist\27\NordLabAI-27.apx` | 9 651 200 | v142 | **да** (27 RUS) |
| 28 | `dist\28\NordLabAI-28.apx` | 10 489 856 | v142 | нет |
| 29 | `dist\29\NordLabAI-29.apx` | 11 570 688 | v143 | нет |
| 30 | `dist\30\NordLabAI-30.apx` | 11 587 072 | v143 | нет |

- `dist\NordLabAI.mcpb` — расширение для Claude Desktop, 845 файлов, ~1,7 МБ.
- `installer\out\NordLabAI-Setup-1.1.1.exe` (59 МБ) и MSI ru/en/de/es (~15 МБ каждый) — собраны
  с правкой регистрации, установлены на Archicad 27. **Выпуск 1.2.0 нужно собрать из текущего
  коммита** (`tools\build-all.ps1`, затем `tools\build-installer.ps1`, версия по умолчанию 1.2.0).
- Сборка запускается и удалённо: на машине в `C:\Work\NordLabAI` выполняется
  `claude remote-control`, окно остаётся открытым.

---

## 4. Проверено вживую (Archicad 27 RUS, 4–6 декабря)

- Setup 1.1.1 ставит файлы и регистрирует плагин; NordLabAI есть в Менеджере расширений, меню
  **NordLab** на месте.
- Claude Code (через `claude mcp add`) нашёл Archicad, прочитал слои и атрибуты проекта.
- Cursor через MCP построил стены с окнами.
- Настройки «Где работает ИИ» отрисовываются и переключаются (проверено и в браузере).

---

## 5. Как это работает

```
Программа с ИИ (Claude Desktop/Code, Cursor, VS Code, LM Studio…)
   │ stdio, MCP
   ▼
mcp/server/index.js (Node) — каталог, рецепты, блок-лист, проверка схем, журнал
   │ HTTP POST 127.0.0.1:19723…19744 (JSON API Archicad)
   ▼
Archicad
 ├─ NordLabAI.apx
 │   ├─ DG::Palette + DG::Browser (CEF) — HTML-палитры из ресурсов
 │   ├─ JS-мост NordLab / NordLabScenario
 │   ├─ рабочие потоки: HTTP к провайдеру, к JSON API, к Files API; UI опрашивает pollEvents
 │   └─ встроенный движок (vendor/tapir) — команды NordLabCommand.*
 └─ палитра «Приложение» — свой чат, когда выбран «Свой ключ API»
```

- Вызовы JSON API из палитр идут с рабочего потока (`tapirStart`, `tapirCallStart/Poll`): JSON
  API выполняет команду на UI-потоке, синхронный вызов вешал Archicad.
- Длинный ответ команды режется одной функцией `compactToolResult` в палитре и в MCP-сервере
  (`tools/check_tool_result.js` сверяет обе копии).
- Файлы пользователя: `%APPDATA%\NordLabAI\settings.json` (в т. ч. `aiMode`),
  `%APPDATA%\NordLabAI\workspaces.jsonl`, данные — `Документы\NordLabAI\`.
- Установка: `C:\Program Files\NordLabAI\` → `apx\` (четыре .apx, `catalog\`, `NordLabAI.mcpb`),
  `mcp\server\`, `docs\` (README, help, `ai-setup.md`), `scripts\Register-AddOn.ps1`.

---

## 6. Структура репозитория

```
CMakeLists.txt            сборка add-on (DevKit, C++17/20, ресурсы, delay-load MEPAPI для 28)
src/                      C++: меню, палитры и JS-мост, чат, документы, сценарии, журнал,
                          NordLabTapirEngine.cpp (генерируется)
vendor/tapir/             исходники движка Tapir 2.1.0 + 4 локальные правки (README.md)
RFIX/                     HTML-палитры: app, settings, commands, scenario, help (+en/de/es), UI-кит
RINT/NordLabAI.grc        меню и описания палитр
mcp/                      MCP-сервер (server/), тесты (test/), manifest.json для .mcpb
installer/                WiX (NordLabAI.wxs), launcher (Setup.cs), Register-AddOn.ps1, оформление, README en/de/es
tools/                    сборка (build*.ps1, setup-build-env.ps1), каталог (fetch_catalog, gen_*),
                          проверки (test_all.py, check_*), live_checks.py, pack_mcpb.py, pack_scenario.py
docs/                     ai-setup.md, knowledge.md, спеки, планы, обзоры, заметки о выпуске, архив
.github/workflows/        checks.yml — проверки на каждый push
catalog/, plugins/, dist/ генерируются, в git не хранятся
web/                      пусто: сайт каталога живёт отдельно (C:\Work\NordLabAI_WEB)
```

---

## 7. Сборка и проверки

```powershell
powershell -ExecutionPolicy Bypass -File tools\setup-build-env.ps1        # один раз, от администратора
python tools\fetch_catalog.py                                            # каталог 2.1.0
powershell -ExecutionPolicy Bypass -File tools\build-all.ps1             # dist\27..30 + NordLabAI.mcpb
powershell -ExecutionPolicy Bypass -File tools\build-installer.ps1       # installer\out, версия 1.2.0
python tools\test_all.py --source                                        # без сборки и Archicad
python tools\live_checks.py                                              # на живом проекте
```

Нельзя терять:

1. **v142** для DevKit 27/28, **v143** для 29/30; C++20 для 29/30.
2. У DevKit 30.3000 нет `CompileResources.py` — берётся из 29 (`AC_RESOURCE_COMPILER`).
3. Ресурсы перекомпилируются принудительно (удаляется `AddOnResources.stamp`).
4. AC28: `/DELAYLOAD:MEPAPI.dll` + `NORDLAB_MEP_DELAYLOAD`; движок не должен импортировать данные из
   MEPAPI (LNK1194).
5. Движок и каталог обновляются **только вместе**, на один тег Tapir; `check_engine_catalog.py`.

Результаты на 6.12: `test_all.py --source` 20/20 (3 группы пропущены: plugins\, подписи, локальные
сценарии), MCP 18/18, длинные ответы 27/27, каталог = движок (832).

---

## 8. Известные проблемы и незакрытое

1. **Archicad 28, 29, 30 не проверены вживую**; особенно 28.0 без MEP v2.
2. **Нет `catalog/labels.json` и `glossary.json`** вне старой машины разработчика: поиск команд
   по-русски/испански/немецки слабее, `test_all` без `--source` падает. Генерируются
   `tools/gen_command_labels.py` с ключом модели.
3. **Установщик не подписан** — Windows показывает «Неизвестный издатель», SmartScreen может
   пугать. Нужен сертификат подписи кода.
4. **Удаление и обновление поверх** не проверены вживую.
5. **Ключ API хранится в `settings.json` открытым** (DPAPI — в бэклоге).
6. **Справка DE/ES** не проверена в немецком и испанском Archicad.
7. **VS Code, Windsurf, LM Studio** — настройки MCP по документации, вживую не пробовались.
8. Тег `v1.0.0` указывает на ad8c126 (самодельная пара MDID, Archicad её отвергает); исправление —
   21d8adb. Новый выпуск — тегом `v1.2.0`.
9. `main` отстаёт: вся работа в `arch/v2` и этой ветке; решение о слиянии — за владельцем.
10. Стартовый лог пишет `menu text 5..7 err=-2130313114` — **это норма**: контрольные запросы к
    несуществующим пунктам меню и должны вернуть ошибку.
11. `scenario.html` частично на английском.

---

## 9. Бэклог

1. Собрать 1.2.0 из этого коммита, проверить установку, удаление и обновление на AC27.
2. Проверить AC28 (в т. ч. 28.0), 29, 30.
3. Сгенерировать `labels.json` и `glossary.json`, хранить их в репозитории или в выпуске.
4. Сертификат подписи кода для Setup и MSI.
5. Слить рабочую ветку в `main`, тег `v1.2.0`, выпуск на GitHub с Setup.
6. DPAPI для ключей; `knowledge_read`; облачный каталог сценариев (сайт → API → вкладка «Облако»).

---

## 10. Принятые решения

- **Движок Tapir вкомпилирован** (MIT), namespace `NordLabCommand`; локальные правки перечислены в
  `vendor/tapir/README.md`.
- **Не упоминать Tapir в пользовательских текстах** (палитры, справка, сайт); в коде и технических
  документах — можно.
- **Лицензия плагина — MIT**; уведомления сторонних компонентов идут в поставке.
- **Провайдеры в палитре — только OpenAI-совместимые**; Claude по подписке — через MCP, а не через
  ключ (подставлять вход по подписке в плагин нельзя).
- **Каталог команд всегда локальный** (офлайн).
- **Node.js не поставляем**: замороженный node.exe не получал бы исправлений безопасности. У Claude
  Desktop свой Node; для остальных — системный Node.js 22+ LTS, ставит пользователь или его ИИ по
  `docs/ai-setup.md`.
- **Онбординг минимальный**: только раздел «Где работает ИИ» в Настройках, без мастеров и выбора
  ИИ в установщике.
- **MDID — только выданный Graphisoft** (`src/NordLabIdentity.h`); самодельная пара отвергается.
- **Диагностика при старте — часть продукта** (`%TEMP%\nordlab-startup.log`).

---

## 11. История

| Дата | Что |
|---|---|
| 2026-11-18…23 | Каркас палитр, каталог 789 команд, подписи, 4 языка, план, области, журнал, рецепты, сценарии, документы |
| 2026-11-26 | Палитра сценария: idle, отложенные действия, канал данных |
| 2026-11-30 | Сборка 27–30, палитра «Команды», справка, пресеты провайдеров, MIT, диагностика старта, сайт каталога (локально), поиск в интернете, установщик 1.0.0 |
| 2026-12-01 | Вызовы JSON API с рабочего потока, пара MDID от Graphisoft, справка на 4 языках, установщик с выбором версий и языка |
| 2026-12-02 | `arch/v2`: движок Tapir встроен в плагин; AC28 — отложенная загрузка MEPAPI |
| 2026-12-04 | MCP-сервер «Claude по подписке»; движок и каталог → Tapir 2.1.0 (832 команды); среда сборки; все четыре версии собраны; AC27 + Claude Code вживую |
| 2026-12-06 | «Где работает ИИ» в Настройках, MCP для других программ, `docs/ai-setup.md`, исправлена регистрация в Archicad, Setup 1.1.1 установлен на AC27; Cursor построил стены с окнами; ревизия перед выпуском 1.2.0 |

---

## 12. Конвенции

- Перед коммитом: `python tools/test_all.py --source` (на машине разработчика — без `--source`).
- Ресурсы (`.grc`, `.html`, `.css`) — только с пересборкой; сборщик делает её сам.
- HTML правится файловыми инструментами или Python с явным UTF-8, не `Set-Content` PowerShell.
- После изменения меню смотреть `%TEMP%\nordlab-startup.log`.
- Новые страницы — в `test_all.py` (JS) и `RFIX/NordLabAIFix.grc` (DATA).
- Команды каталога не выдумывать: только из `catalog/`.
