# NordLab UI kit

![Палитра сценария на UI-ките](ui-preview.png)

Иконки в Application-палитре — **Lucide** (ISC), инлайн-SVG без CDN/шрифтов. UI-кит
`nordlab-ui.css` используется в палитре сценария и кастомных `ui.html`.

Компактный набор CSS-компонентов для палитр NordLabAI. Живёт в `RFIX/nordlab-ui.css`
(ресурс `DATA 104`) и **автоматически вставляется в `<head>`** палитры сценария — и в
автоформу, и в кастомный `ui.html`. Свои стили страницы подключать не нужно; если нужно
переопределить — обычный `<style>` в `ui.html` идёт после кита и выигрывает.

Почему свой кит, а не Bootstrap/Tailwind/Shoelace:

- всё локально, без CDN, сборки и внешних шрифтов — CEF внутри Archicad работает офлайн;
- компактный вид под палитры Archicad (12 px, Segoe UI, серые панели, синий акцент);
- предсказуемые имена классов, которые ИИ может использовать без «сборки»;
- один CSS-файл (~10 КБ) вместо десятков килобайт универсального фреймворка.

## Как выглядит кастомная страница

```html
<!DOCTYPE html>
<html lang="en">
<head><meta charset="utf-8"><title>My scenario</title></head>
<body class="nl-app">
  <header class="nl-header">
    <div class="nl-title">
      <span class="nl-avatar">◆</span>
      <div><h1>Мой сценарий</h1><div class="nl-sub">краткое описание</div></div>
    </div>
    <div class="nl-badges"><span class="nl-badge nl-badge--draft" id="badge">draft</span></div>
  </header>

  <main class="nl-body">
    <div class="nl-card">
      <div class="nl-grid nl-grid--2">
        <div class="nl-field">
          <div class="nl-label">Файл <span class="nl-req">*</span></div>
          <select class="nl-select" id="file"></select>
          <div class="nl-hint">Excel из папки data/in</div>
        </div>
        <div class="nl-field">
          <div class="nl-label">Разделитель</div>
          <input class="nl-input" id="delim" value=";">
        </div>
      </div>
    </div>
    <div class="nl-actions">
      <button class="nl-btn nl-btn--primary" id="run">Run</button>
      <button class="nl-btn" id="dry">Dry-run</button>
      <span class="nl-spacer"></span>
      <button class="nl-btn nl-btn--ghost" id="close">Close</button>
    </div>
    <div class="nl-card nl-log-card">
      <div class="nl-log-head">Log</div>
      <div class="nl-log" id="log"></div>
    </div>
  </main>
  <footer class="nl-footer" id="status">ready</footer>

  <script>
    const $ = (s) => document.querySelector(s);
    let ctx;

    async function init () {
      for (let i = 0; i < 80 && !window.NordLabScenario; i++) await new Promise(r => setTimeout(r, 50));
      ctx = JSON.parse(await NordLabScenario.context());

      const files = (ctx.lists && ctx.lists.files) || [];
      $('#file').innerHTML = files.map(f => '<option value="' + f.path + '">' + f.name + '</option>').join('');
      if (ctx.values && ctx.values.file) $('#file').value = ctx.values.file;

      setInterval(async () => {
        const events = JSON.parse(await NordLabScenario.poll() || '[]');
        for (const ev of events) {
          const line = document.createElement('div');
          line.className = 'nl-log-line' + (ev.type === 'error' ? ' nl-log-line--err' : (ev.type === 'done' ? ' nl-log-line--ok' : ''));
          line.textContent = ev.text || JSON.stringify(ev);
          $('#log').prepend(line);
        }
      }, 500);
    }

    async function start (dry) {
      const values = { file: $('#file').value, delimiter: $('#delim').value };
      const res = JSON.parse(await NordLabScenario.submit(JSON.stringify(values)));
      if (!res.ok) { $('#status').textContent = res.error || 'invalid values'; return; }
      await (dry ? NordLabScenario.dryRun() : NordLabScenario.run());
    }

    $('#run').addEventListener('click', () => start(false));
    $('#dry').addEventListener('click', () => start(true));
    $('#close').addEventListener('click', () => NordLabScenario.close());
    init();
  </script>
</body>
</html>
```

## Токены темы

Кит читает CSS-переменные; наиболее полезные:

| Переменная | Назначение |
|---|---|
| `--nl-accent`, `--nl-accent-d` | акцентный цвет и его тёмный вариант |
| `--nl-bg`, `--nl-panel`, `--nl-surface` | фон, панель, карточка |
| `--nl-text`, `--nl-dim` | текст, приглушённый текст |
| `--nl-ok`, `--nl-warn`, `--nl-err` | статусы |
| `--nl-pad`, `--nl-gap` | плотность (шаблон меняет их пресетом) |
| `--nl-radius`, `--nl-font`, `--nl-mono` | радиус, шрифты |

Сценарий может задать акцент через `design.accent` в манифесте — шаблон применяет его
автоматически. В кастомной странице: `document.documentElement.style.setProperty('--nl-accent', '#00a0d1')`.

## Компоненты

| Класс | Что это |
|---|---|
| `.nl-app` | корневой layout палитры (колонка на всю высоту) |
| `.nl-header`, `.nl-title`, `.nl-avatar`, `.nl-sub` | шапка с иконкой, заголовком и подзаголовком |
| `.nl-badges`, `.nl-badge`, `--draft`, `--saved`, `--ai`, `--err` | бейджи статусов |
| `.nl-body` | прокручиваемая область |
| `.nl-card` | белая карточка с рамкой и тенью |
| `.nl-grid`, `.nl-grid--2` | сетка полей (1 или 2 колонки) |
| `.nl-field`, `.nl-label`, `.nl-req`, `.nl-hint`, `.nl-field--invalid` | поле формы |
| `.nl-input`, `.nl-select`, `.nl-textarea`, `.nl-input-group`, `.nl-unit` | контролы и единицы |
| `.nl-check`, `.nl-check-text` | чекбокс с подписью |
| `.nl-errors`, `.is-visible` | блок ошибок валидации |
| `.nl-actions`, `.nl-spacer` | строка кнопок |
| `.nl-btn`, `--primary`, `--danger`, `--ghost` | кнопки |
| `.nl-banner`, `.nl-callout` | предупреждение / подсказка |
| `.nl-log-card`, `.nl-log`, `.nl-log-line`, `--ok`, `--err` | лог событий |
| `.nl-table` | таблица (для предпросмотра данных) |
| `.nl-empty`, `.nl-muted`, `.nl-mono`, `.nl-hidden`, `.nl-row` | утилиты |

## Правила для ИИ-страницы

1. Один HTML-файл, без внешних CDN, шрифтов и картинок.
2. Кит не дублировать — он уже вставлен; переопределения — только своим `<style>`.
3. Схема параметров остаётся контрактом: значения уходят через `NordLabScenario.submit(JSON)`.
4. Run/Dry-run — через `NordLabScenario.run()` / `dryRun()`; события — `poll()` раз в 500 мс.
5. Не делать навигацию на внешние сайты и не использовать `fetch` к внешним API.
