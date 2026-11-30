# Состояние сайта каталога сценариев

Обновлено: **30 ноября 2026**. Репозиторий: `D:\Tapir_Test\nordlab-site` (отдельный git,
6 коммитов). Состояние плагина — `PROJECT_STATE.md` в репозитории NordLabAI.

---

## 1. Что это и в каком оно состоянии

Локальный сайт-каталог сценариев NordLabAI: витрина плагина, библиотека `.nlscenario`,
страницы сценариев, скачивание с счётчиком и JSON-каталог для палитры «Облако».

Сейчас работает **только локально**:

```
http://127.0.0.1:8010/
```

Развёртывания нет, регистрации нет, публикации нет. Данные — SQLite и файлы на диске.

---

## 2. Стек

| Компонент | Версия / решение |
|---|---|
| Python | 3.12 (venv `.venv` в папке проекта) |
| Django | 6.1.3 |
| БД | SQLite `db.sqlite3` (на VPS планируется Postgres) |
| Файлы пакетов | `media/packages/` (FileField) |
| Шаблоны | Django templates (`templates/catalog/`) |
| CSS | `static/site.css`, страница справки самодостаточна |
| Сервер | `manage.py runserver 127.0.0.1:8010 --noreload` |

Запуск:

```powershell
cd D:\Tapir_Test\nordlab-site
.\.venv\Scripts\python.exe manage.py migrate
.\.venv\Scripts\python.exe manage.py import_packages
.\.venv\Scripts\python.exe manage.py runserver 127.0.0.1:8010
```

Важно: шаблоны кэшируются запущенным процессом — после правки шаблонов сервер нужно
перезапустить (проверено: без перезапуска страница отдавалась старая).

---

## 3. Структура

```
manage.py
nordlab/            settings, urls, wsgi/asgi
catalog/
  models.py         Scenario, Version
  views.py          index, list, detail, download, api_catalog
  urls.py           "/", "/scenarios/", "/s/<slug>/", "/download/<slug>/<version>/", "/api/v1/catalog.json"
  admin.py          админка сценариев и версий
  management/commands/import_packages.py
templates/catalog/  base, index, list, detail
static/             site.css, help.html
README.md           краткая инструкция
```

---

## 4. Модель данных

**Scenario** — `slug` (уникальный, = id пакета), `title`, `summary`, `description`, `tags`
(JSON), `effects` (`read` / `write`), `author`, `hidden`, `downloads`, `created_at`,
`updated_at`.

**Version** — FK `scenario`, `version`, `sha256`, `size`, `manifest` (JSON), `commands` (JSON),
`tapir_version`, `changelog`, `package` (FileField), `downloads`, `created_at`;
уникальность (`scenario`, `version`), сортировка по `created_at` убыванию.

---

## 5. Страницы и поведение

| URL | Что делает |
|---|---|
| `/` | лендинг плагина: «ИИ-ассистент внутри Archicad», что умеет (6 карточек), 4 режима, как начать (3 шага), безопасность, свежие сценарии, FAQ |
| `/scenarios/` | каталог: поиск `?q=`, фильтр `?effects=read\|write`, сортировка `?sort=new\|downloads\|title`, счётчик «N шт.» |
| `/s/<slug>/` | страница сценария: описание, бейджи (эффект, версия, скачивания, автор), кнопка «Скачать», список команд, таблица версий |
| `/download/<slug>/<version>/` | отдаёт `.nlscenario` как attachment, увеличивает счётчики сценария и версии |
| `/api/v1/catalog.json` | каталог для палитры, формат `nordlab-catalog/1`, `charset=utf-8` |
| `/static/help.html` | полное руководство (копия `RFIX/help.html` из плагина) |
| `/admin/` | Django-админка |

### Контракт `catalog.json`

```json
{
  "format": "nordlab-catalog/1",
  "count": 2,
  "scenarios": [{
    "id": "windows-sill-by-height",
    "title": "…", "summary": "…", "effects": "write", "author": "",
    "tags": [], "version": "1.0.0", "versions": ["1.0.0"],
    "commands": ["GetElementsByCriteria", "SearchProperties", "…"],
    "bytes": 6692, "sha256": "…", "tapirVersion": "2.0.0",
    "downloads": 1, "updated_at": "2026-11-30T…",
    "download_url": "http://127.0.0.1:8010/download/windows-sill-by-height/1.0.0/"
  }]
}
```

Именно этот формат будет читать вкладка «Облако» в палитре «Команды»: адрес каталога
настраивается, поля не меняются при переезде на VPS.

---

## 6. Наполнение: как сценарий попадает на сайт

1. В репозитории плагина: `python tools\pack_scenario.py --all` →
   `dist\scenarios\<id>-<version>.nlscenario` (zip: `manifest.json` + `scenario.json` +
   `ui.html` + `README.md`; в манифесте sha256 файлов, команды, эффекты, версия Tapir).
2. Импорт: `manage.py import_packages [путь]` — папка или один файл. Повтор той же версии
   пропускается, новая версия добавляется к существующему сценарию, автор берётся из манифеста
   или из `--author`.

Сейчас импортировано два пакета: `windows-sill-by-height` (write, 6 692 Б) и `tmp-story-check`
(read, 941 Б). Второй — тестовый мусор, его стоит убрать перед публикацией каталога.

---

## 7. Состояние репозитория сайта

```
d4a78df Guide: provider list and the new first-run step
8313731 Site: no Tapir in the landing, catalogue or guide
e833692 Help: Tapir is a separate add-on, the command catalog is ours
9bba215 Publish the user guide and link it from the header
6452cf5 Landing: describe the plugin, its capabilities, modes, install and safety
c6947bb Local scenario catalogue: Django site with packages, search and catalog.json API
```

В git не попадают (см. `.gitignore`): `.venv/`, `db.sqlite3`, `media/`, `__pycache__`.
То есть база и пакеты — локальные; при переезде на сервер их нужно переносить отдельно.

Запущенный процесс: `runserver 127.0.0.1:8010` (порт занят только локально).

---

## 8. Чего ещё нет

1. **Регистрации и входа** — нет ни пользователей, ни токенов.
2. **Публикации** — нет `POST /api/v1/publish`; сценарии попадают только через
   `import_packages`.
3. **Личного кабинета** — «мои сценарии», токены, статистика.
4. **Жалоб и скрытия** — поле `hidden` есть в модели, но UI и процедуры нет.
5. **Тестов** — у сайта нет ни одного автотеста.
6. **Развёртывания** — нет nginx/gunicorn/Postgres, домена и TLS.
7. **Дублирования руководства** — `static/help.html` копируется вручную из `RFIX/help.html`
   плагина; нужен один источник (генерировать/симлинк).
8. **Пагинации и версий на странице сценария** — при росте каталога понадобится.
9. **Ссылки «Облако» в плагине** — вкладка ещё не реализована, сайт её опережает.

---

## 9. План по сайту (согласован ранее)

1. **Регистрация и токены**: e-mail + пароль или GitHub OAuth; токен для плагина в профиле.
2. **Публикация**: `POST /api/v1/publish` (multipart `.nlscenario`), сервер проверяет только
   формат, размер ≤ 5 МБ, читаемость `manifest.json`, свободные `id/version`.
3. **Мои сценарии**: список, публикация новой версии, снятие с публикации.
4. **Жалобы и скрытие**: `hidden`, причина, ручной разбор.
5. **Развёртывание**: VPS в РФ (Ubuntu 24.04), Docker Compose (nginx + gunicorn + Postgres +
   certbot), домен `scenarios.nordlab.net`, TLS Let's Encrypt, бэкапы `pg_dump` + `rsync`.
6. **Обновления у скачавших**: «доступна v1.3», changelog, обновление из палитры.
7. **Совместимость**: `catalog.json` и `.nlscenario` не меняются — плагин переключается только
   на новый базовый URL.

---

## 10. Проверки, которые уже делались

- Все страницы отдают 200: `/`, `/scenarios/`, `/s/<id>/`, `/api/v1/catalog.json`,
  `/static/help.html`.
- Поиск «окна» находит сценарий, `?q=zzzz` — «Ничего не найдено».
- Скачивание: 200, `Content-Disposition: attachment`, файл 6 692 Б, счётчик увеличивается.
- JSON: `application/json; charset=utf-8`, `count` и поля соответствуют контракту.
- В текстах страниц нет упоминаний Tapir.
