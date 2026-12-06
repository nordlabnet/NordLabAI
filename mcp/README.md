# NordLab MCP — Archicad из Claude по подписке

Локальный MCP-сервер: Claude Desktop или Claude Code (по подписке пользователя) работает с открытым
проектом Archicad через команды, которые регистрирует плагин NordLabAI (`NordLabCommand.*`, движок Tapir 2.1.0,
ветка `arch/v2`). Запросов к API моделей плагин в этом режиме не делает. План — `docs/plan-claude-mcp.md`.

```
Claude ── stdio/MCP ── mcp/server/index.js ── HTTP 127.0.0.1:19723…19744 ── Archicad + NordLabAI.apx
```

## Инструменты

| Инструмент | Что делает |
|---|---|
| `archicad_status` | найти запущенные Archicad, версию, проект, есть ли команды NordLab, рабочая область журнала |
| `select_archicad` | выбрать экземпляр Archicad (`port`) и/или рабочую область (`workspace`) |
| `find_commands` | поиск по каталогу (имя, описание, подписи RU/EN/ES/DE, глоссарий) |
| `get_command` | схемы входа/выхода, пример, риск |
| `find_recipes` | проверенные цепочки из `recipes.json` |
| `run_command` | проверка параметров по схеме → `dry_run` или запуск → запись в журнал |
| `read_journal` | последние записи журнала области (и из палитры, и из Claude) |

Защита:
- неизвестные команды и команды из `unsafe_commands.json` не запускаются;
- параметры проверяются по `inputSchema` до отправки в Archicad (проверено на 723 примерах каталога
  2.0.0 и рецептах и на 763 примерах 2.1.0 — ни одного ложного отказа). Это важно: встроенный движок не
  отдаёт Archicad общие определения схем, и сам Archicad части запроса по `$ref` не проверяет;
- `dry_run: true` — для 31 команды с собственным `dryRun` это настоящий предпросмотр в Archicad (ничего не
  меняется, шага отмены нет), для остальных — только проверка схемы;
- `confirm: true` после согласия пользователя нужен для удаления, для команд Teamwork / файлов /
  библиотек (`TeamworkSend`, `Open…`, `Save…`, `Merge…`, `Reset…`, `IFCFileOperation` и т. п.) и для
  повтора изменения, которое уже прошло с теми же параметрами за последние 30 минут;
- слишком длинный ответ команды (больше 120 000 символов) приходит как правильный JSON: первые элементы
  длинных списков, их настоящая длина и просьба сузить запрос (`server/compact.js`, тот же код, что в палитре);
- `archicad_status` отдаёт инструкции рабочей области (`.nordlab\instructions.md`) и предупреждает, если
  версия движка не совпадает с версией каталога.

## Установка

**Claude Desktop:** собрать пакет и открыть его двойным щелчком (или «Настройки → Расширения»):

```powershell
python tools\fetch_catalog.py --tag 2.1.0   # если catalog\ ещё нет
python tools\pack_mcpb.py                    # -> dist\NordLabAI.mcpb
```

Внутри пакета — сервер и каталог; Claude Desktop запускает его своим Node, ставить ничего не нужно.

**Claude Code:** нужен Node.js 22+ (LTS).

```powershell
claude mcp add nordlab -- node C:\path\to\NordLabAI\mcp\server\index.js
```

**Другие программы (Cursor, VS Code, Windsurf, LM Studio…):** проще всего — в Archicad
«NordLab → Settings → Где работает ИИ → Другая программа с ИИ»: выбрать программу, нажать
«Скопировать», вставить туда, куда сказано. Ещё проще — попросить свой ИИ: «Прочитай
`C:\Program Files\NordLabAI\docs\ai-setup.md` и подключи NordLab» (`docs/ai-setup.md`: пошаговая
инструкция для ИИ, вместе с установкой Node.js). Node.js NordLab не поставляет: свой Node есть
только у Claude Desktop, для остальных нужен системный Node.js 22+ LTS. Вручную, формат `mcpServers` (Cursor `~/.cursor/mcp.json`, Windsurf
`~/.codeium/windsurf/mcp_config.json`, LM Studio `mcp.json`):

```json
{ "mcpServers": { "nordlab": {
  "command": "C:\\Program Files\\NordLabAI\\mcp\\node.exe",
  "args": ["C:\\Program Files\\NordLabAI\\mcp\\server\\index.js"] } } }
```

VS Code (`MCP: Open User Configuration`) — то же внутри `"servers"` с `"type": "stdio"`.
Проверено живьём только с Claude; маленькие локальные модели с 800 командами справляются плохо.

## Настройки (переменные окружения)

| Переменная | Значение |
|---|---|
| `NORDLAB_PORT` | один порт Archicad; без неё — поиск по 19723–19744 |
| `NORDLAB_CATALOG` | папка каталога (`index.json`); иначе — рядом с сервером, `Program Files\NordLabAI\apx\catalog`, `catalog\` репозитория |
| `NORDLAB_WORKSPACE` | id или имя рабочей области для журнала; иначе — последняя существующая из `%APPDATA%\NordLabAI\workspaces.jsonl` |
| `NORDLAB_TIMEOUT_MS` | таймаут одной команды (по умолчанию 180 000) |

## Проверки

```powershell
node mcp\test\test.js            # 18 проверок, без Archicad (поддельный JSON API)
node tools\check_tool_result.js  # длинные ответы: палитра и сервер режут одинаково
python tools\test_all.py   # включает этот набор
```
