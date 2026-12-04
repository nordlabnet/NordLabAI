# NordLab MCP — Archicad из Claude по подписке

Локальный MCP-сервер: Claude Desktop или Claude Code (по подписке пользователя) работает с открытым
проектом Archicad через команды, которые регистрирует плагин NordLabAI (`NordLabCommand.*`, ветка
`arch/v2`). Запросов к API моделей плагин в этом режиме не делает. План — `docs/plan-claude-mcp.md`.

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

Защита: неизвестные команды и команды из `unsafe_commands.json` не запускаются; риск `delete`
требует `confirm: true`; параметры проверяются по `inputSchema` до отправки в Archicad (проверено на
723 примерах из каталога и рецептах — ни одного ложного отказа).

## Установка

**Claude Desktop:** собрать пакет и открыть его двойным щелчком (или «Настройки → Расширения»):

```powershell
python tools\fetch_catalog.py --tag 2.0.0   # если catalog\ ещё нет
python tools\pack_mcpb.py                    # -> dist\NordLabAI.mcpb
```

Внутри пакета — сервер и каталог; Claude Desktop запускает его своим Node, ставить ничего не нужно.

**Claude Code:** нужен Node 18+.

```powershell
claude mcp add nordlab -- node C:\path\to\NordLabAI\mcp\server\index.js
```

## Настройки (переменные окружения)

| Переменная | Значение |
|---|---|
| `NORDLAB_PORT` | один порт Archicad; без неё — поиск по 19723–19744 |
| `NORDLAB_CATALOG` | папка каталога (`index.json`); иначе — рядом с сервером, `Program Files\NordLabAI\apx\catalog`, `catalog\` репозитория |
| `NORDLAB_WORKSPACE` | id или имя рабочей области для журнала; иначе — последняя существующая из `%APPDATA%\NordLabAI\workspaces.jsonl` |
| `NORDLAB_TIMEOUT_MS` | таймаут одной команды (по умолчанию 180 000) |

## Проверки

```powershell
node mcp\test\test.js      # 15 проверок, без Archicad (поддельный JSON API)
python tools\test_all.py   # включает этот набор
```
