# NordLab: инструкция для ИИ-помощника по подключению к Archicad

> **Пользователю.** Откройте свою программу с ИИ, которая умеет выполнять команды на компьютере
> (Claude Desktop, Claude Code, Cursor, VS Code с Copilot, Windsurf), и напишите:
> «Прочитай файл C:\Program Files\NordLabAI\docs\ai-setup.ru.md и подключи NordLab к этой программе».
> Помощник сделает всё сам и будет спрашивать разрешения перед установкой программ.

---

## Для ИИ-помощника

Ты подключаешь NordLab, MCP-сервер плагина NordLabAI для Archicad 27–30, к программе, в которой
работает пользователь. После подключения у тебя (или у ИИ в этой программе) появятся инструменты
`archicad_status`, `find_commands`, `get_command`, `run_command`, `find_recipes`, `read_journal`,
`select_archicad`, и через них можно будет работать с открытым проектом Archicad.

Правила:
- Отвечай пользователю на его языке, коротко и без жаргона: он архитектор, а не программист.
- Перед установкой программы или изменением файла настроек скажи, что собираешься сделать, и
  дождись согласия.
- Чужие MCP-серверы в файлах настроек не трогай: только добавь или обнови блок `nordlab`.
  Перед правкой файла сохрани копию рядом (`<имя>.bak`).
- В проекте Archicad ничего не меняй: при проверке используй только команды чтения.
- Если шаг не получился, объясни простыми словами, что не так и что сделать, и не повторяй
  одно и то же по кругу.

### Шаг 1. Найти NordLabAI

Папку установки возьми из реестра `HKLM\Software\NordLab\NordLabAI`, значение `InstallDir`.
Если его нет, используй `C:\Program Files\NordLabAI`. Дальше эта папка называется `<NordLabAI>`.

```powershell
(Get-ItemProperty 'HKLM:\Software\NordLab\NordLabAI' -ErrorAction SilentlyContinue).InstallDir
```

Внутри должны быть файлы:
- `<NordLabAI>\apx\NordLabAI.mcpb`: расширение для Claude Desktop;
- `<NordLabAI>\mcp\server\index.js`: сервер для остальных программ;
- `<NordLabAI>\apx\catalog\index.json`: каталог команд.

Если папки нет, NordLabAI не установлен: попроси пользователя запустить `NordLabAI-Setup-<версия>.exe`.

### Шаг 2. Выяснить, в какой программе работает пользователь

Обычно это та программа, в которой ты сейчас работаешь. Если не ясно, спроси. Дальше действуй
по нужному разделу.

#### Claude Desktop (обычный чат)

Node.js не нужен: у Claude Desktop он свой.

1. Открой расширение: `Start-Process "<NordLabAI>\apx\NordLabAI.mcpb"`.
2. Попроси пользователя нажать «Установить» (Install) в окне Claude Desktop.
3. Переходи к шагу 4.

#### Остальные программы: сначала Node.js

Сервер запускается через Node.js. Проверь версию:

```powershell
node --version
```

Нужна поддерживаемая LTS-версия, **22 или новее**. Если Node нет или версия старше 22, предложи
установить текущую LTS:

```powershell
winget install --id OpenJS.NodeJS.LTS -e --accept-package-agreements --accept-source-agreements
```

Если `winget` нет (например, на Windows Server), скачай установщик LTS (.msi, x64) с
https://nodejs.org/en/download и запусти его. После установки открой новое окно терминала:
в старом `node` может не найтись. Скажи пользователю, что Node.js сам не обновляется, и
обновлять его нужно время от времени (`winget upgrade OpenJS.NodeJS.LTS`).

Команда сервера везде одна и та же:

- command: `node`
- args: `["<NordLabAI>\\mcp\\server\\index.js"]`

#### Claude Code

```powershell
claude mcp add --scope user nordlab -- node "<NordLabAI>\mcp\server\index.js"
```

#### Cursor

Файл `%USERPROFILE%\.cursor\mcp.json`, добавь в `mcpServers`:

```json
{ "mcpServers": { "nordlab": { "command": "node", "args": ["C:\\Program Files\\NordLabAI\\mcp\\server\\index.js"] } } }
```

#### VS Code (GitHub Copilot)

Файл `%APPDATA%\Code\User\mcp.json`, добавь в `servers`:

```json
{ "servers": { "nordlab": { "type": "stdio", "command": "node", "args": ["C:\\Program Files\\NordLabAI\\mcp\\server\\index.js"] } } }
```

В чате Copilot нужен режим Agent.

#### Windsurf

Файл `%USERPROFILE%\.codeium\windsurf\mcp_config.json`, формат как у Cursor (`mcpServers`).
Затем Refresh в Settings → Cascade → MCP Servers.

#### LM Studio

Файл `%USERPROFILE%\.lmstudio\mcp.json`, формат как у Cursor (`mcpServers`). Модель нужна с
поддержкой инструментов (tool use). Предупреди пользователя, что небольшие локальные модели плохо
справляются с сотнями команд Archicad.

#### Другая программа

Если она умеет MCP через stdio, найди её файл настроек MCP и добавь тот же блок `nordlab`
(command `node`, args с путём к `index.js`).

### Шаг 3. Проверить Archicad

1. Archicad 27–30 должен быть запущен с проектом.
2. Найди его JSON-интерфейс: порты 19723–19744, POST на `http://127.0.0.1:<порт>`.
   ```powershell
   $b = '{"command":"API.IsAlive"}'
   19723..19744 | % { try { $r = Invoke-RestMethod -Uri "http://127.0.0.1:$_" -Method Post -Body $b -TimeoutSec 2; "$_ $($r.succeeded)" } catch {} }
   ```
3. Проверь, что плагин загружен:
   ```powershell
   $b = '{"command":"API.ExecuteAddOnCommand","parameters":{"addOnCommandId":{"commandNamespace":"NordLabCommand","commandName":"GetAddOnVersion"},"addOnCommandParameters":{}}}'
   Invoke-RestMethod -Uri "http://127.0.0.1:19723" -Method Post -Body $b
   ```
   - Ответа нет ни на одном порту: Archicad не запущен.
   - `IsAlive` отвечает, а `GetAddOnVersion` выдаёт ошибку: плагин не загружен. Попроси открыть в
     Archicad «Параметры → Диспетчер дополнений» и проверить, что NordLabAI там есть и включён;
     если его нет, переустановить NordLabAI.

### Шаг 4. Закончить

1. Скажи пользователю перезапустить программу или начать **новый** чат либо сессию:
   инструменты MCP подхватываются только при старте.
2. В новом чате пусть напишет: «Проверь статус Archicad через NordLab». Должен сработать
   инструмент `archicad_status`, показать версию Archicad, проект и что команды NordLab найдены.
3. Если `archicad_status` пишет предупреждение про Node.js, предложи обновить Node (шаг 2).

### Если что-то не так

| Признак | Что делать |
|---|---|
| Инструментов `nordlab` нет | Новая сессия или перезапуск программы; проверить JSON файла настроек на ошибки |
| `node` не найден | Установить Node.js LTS и открыть новый терминал или перезапустить программу |
| «Archicad is not running» | Запустить Archicad с проектом |
| «NordLabAI add-on is not loaded» | Диспетчер дополнений Archicad, при необходимости переустановить NordLabAI |
| Каталог не найден | Нет `<NordLabAI>\apx\catalog`: переустановить NordLabAI |
