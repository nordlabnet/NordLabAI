# Идентификаторы аддона NordLabAI

Зафиксировано: 2026-11-18.

| Поле | Значение | Диапазон |
|---|---|---|
| Название аддона | `NordLabAI` | — |
| Developer ID | `947022919` | uint32 |
| MDID (local ID) | `3866840139` | uint32 |

Пара (**Developer ID**, **MDID**) — это глобально уникальный идентификатор аддона в Archicad.
Developer ID принадлежит разработчику, MDID — конкретному аддону.

## Куда это прописывается

### 1. Ресурс аддона — `RFIX/NordLabAIFix.grc`

Именно здесь Archicad читает идентификатор (ресурс `'MDID'` с ID `32500`):

```
/* *****************************************************************************
// Non-localizable resource description
// ****************************************************************************/

'MDID' 32500 "Add-On Identifier" {
	947022919
	3866840139
}
```

Для сравнения, как это выглядит у примеров Graphisoft (`Examples/Browser_Control/RFIX/Browser_ControlFix.grc`):

```
#include "MDIDs_APICD.h"

'MDID' 32500 "Add-On Identifier" {
	MDID_APICD                 // 1193553710 — Developer ID Graphisoft
	MDID_APICD_BrowserControl  // 602         — MDID примера
}
```

### 2. Заголовок для кода — `Src/NordLabIdentity.h`

```cpp
#pragma once

#define NORDLABAI_NAME          "NordLabAI"
#define NORDLABAI_DEVELOPER_ID  947022919u
#define NORDLABAI_MDID          3866840139u
```

Нужен там, где API требует пару идентификаторов: `ACAPI_AddOnObject_*` (хранение данных в проекте),
`ACAPI_ModulData_*`, регистрация help-локации (`DG::RegisterAdditionalHelpLocation`),
установка HTTP-обработчиков (`ACAPI_AddOnCommand` / HTTP handlers), логирование.

### 3. Имя выходного файла — `CMakeLists.txt`

```cmake
set (AC_ADDON_NAME "NordLabAI" CACHE STRING "Add-On name.")
```

Даёт на выходе `NordLabAI.apx`.

## Правила, чтобы не сломать

- **Не менять эти числа** после первой публикации: по паре ID Archicad узнаёт аддон, привязывает к нему
  сохранённые данные проекта (`AddOnObject`/`ModulData`) и настройки. Смена ID = «новый» аддон для AC.
- **Не занимать чужие ID**: диапазон `MDIDs_Public.h` в DevKit (`MDID_GS1`, `MDID_GS2`, `MDID_APICD`,
  `MDID_GSDEV` и их производные) принадлежит Graphisoft.
- Для новых аддонов того же разработчика брать новый MDID, Developer ID оставлять тем же.

## Чек-лист при сборке

- [ ] `RFIX/NordLabAIFix.grc` содержит `'MDID' 32500` с парой `947022919 / 3866840139`
- [ ] `AC_ADDON_NAME = NordLabAI` → файл `NordLabAI.apx`
- [ ] `Src/NordLabIdentity.h` совпадает с ресурсом (числа один-в-один)
- [ ] После установки: Options → Add-On Manager показывает `NordLabAI` без ошибок
