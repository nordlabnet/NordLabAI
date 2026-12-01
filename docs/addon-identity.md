# Идентификаторы аддона NordLabAI

Пара **(Developer ID, MDID)** — глобально уникальный идентификатор аддона в Archicad. Developer ID
принадлежит разработчику, MDID — конкретному аддону.

Конкретные числа **не документируются здесь намеренно**: они записаны ровно в двух местах и должны
совпадать один-в-один.

| Где | Что содержит |
|---|---|
| `RFIX/NordLabAIFix.grc` | ресурс `'MDID' 32500` — то, что читает Archicad |
| `Src/NordLabIdentity.h` | `NORDLABAI_DEVELOPER_ID`, `NORDLABAI_MDID` — то, что использует код |

## Как это выглядит

Ресурс (`RFIX/NordLabAIFix.grc`):

```
'MDID' 32500 "Add-On Identifier" {
	<developer id>
	<local id>
}
```

Заголовок для кода (`Src/NordLabIdentity.h`):

```cpp
#define NORDLABAI_NAME          "NordLabAI"
#define NORDLABAI_DEVELOPER_ID  <developer id>u
#define NORDLABAI_MDID          <local id>u
```

Для сравнения, у примеров Graphisoft идентификаторы берутся из `MDIDs_Public.h`:

```
#include "MDIDs_APICD.h"

'MDID' 32500 "Add-On Identifier" {
	MDID_APICD                 // Graphisoft
	MDID_APICD_BrowserControl  // конкретный пример
}
```

Пара нужна там, где API требует идентификатор аддона: `ACAPI_AddOnObject_*` (данные в проекте),
`ACAPI_ModulData_*`, регистрация help-локации, HTTP-обработчики, логирование.

## Почему пару нельзя придумать

Archicad проверяет, что пара выдана Graphisoft. На самодельные или перепутанные числа он
отвечает «This add-on cannot be validated. Please contact the distributor.» и не загружает
аддон (это описано в FAQ DevKit, раздел про MDID). Поэтому пару можно заменить только на
новую, сгенерированную Graphisoft для учётной записи разработчика; текущая получена 2026-11-18
и менять её без новой выданной пары нельзя.

## Правила, чтобы не сломать

- **Не менять числа** после первой публикации: по паре ID Archicad узнаёт аддон и привязывает к нему
  сохранённые данные проекта. Смена ID = «новый» аддон для Archicad.
- **Не занимать чужие ID**: диапазон `MDIDs_Public.h` в DevKit (`MDID_GS1`, `MDID_GS2`, `MDID_APICD`,
  `MDID_GSDEV` и производные) принадлежит Graphisoft.
- Для нового аддона того же разработчика берётся новый MDID, Developer ID остаётся прежним.
- Значения не дублируются в README, на сайте и в публичных заметках — только в этих двух файлах.

## Чек-лист при сборке

- [ ] `RFIX/NordLabAIFix.grc` содержит `'MDID' 32500` с парой из `Src/NordLabIdentity.h`
- [ ] `AC_ADDON_NAME = NordLabAI` → файл `NordLabAI.apx`
- [ ] После установки: Options → Add-On Manager показывает `NordLabAI` без ошибок
