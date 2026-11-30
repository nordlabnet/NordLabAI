# Сторонние компоненты и лицензии

NordLabAI распространяется по лицензии MIT (см. `LICENSE`). Ниже — то, что используется
внутри и требует сохранения уведомлений.

## Tapir Additional JSON Commands Add-On

- Источник: https://github.com/ENZYME-APD/tapir-archicad-automation (тег `2.0.0`).
- Лицензия: MIT, Copyright (c) 2024 Enzyme APD.
- Как используется: NordLabAI обращается к Tapir по HTTP (`127.0.0.1:19723`) и поставляет
  каталог команд `catalog/`, собранный из `docs/commands.json` этого репозитория. Каталог —
  производная работа, поэтому уведомление сохраняется вместе с ним (см. `catalog/meta.json`).
- Если в поставку включается сам `.apx` Tapir (например, в инсталляторе), рядом кладётся
  копия этой лицензии.

Текст лицензии:

```
MIT License

Copyright (c) 2024 Enzyme APD

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## RapidJSON

- Источник: https://github.com/Tencent/rapidjson (поставляется вместе с Archicad API Development Kit).
- Лицензия: MIT, Copyright (C) 2015 THL A29 Limited, a Tencent company, and Milo Yip.
- Как используется: разбор JSON в плагине (документы, сценарии). Компилируется в `.apx`,
  поэтому уведомление включено в поставку.

Текст лицензии:

```
Tencent is pleased to support the open source community by making RapidJSON available.

Copyright (C) 2015 THL A29 Limited, a Tencent company, and Milo Yip.

RapidJSON is licensed under the MIT License:

Permission is hereby granted, free of charge, to any person obtaining a copy of this software
and associated documentation files (the "Software"), to deal in the Software without
restriction, including without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or
substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING
BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

## Archicad API Development Kit и сам Archicad

NordLabAI собирается с помощью Archicad API Development Kit и работает внутри Archicad.
Это отдельные продукты Graphisoft со своими условиями (API Development Kit License
Agreement / EULA Archicad); они не входят в MIT-лицензию NordLabAI. Плагин не включает
и не перераспространяет двоичные файлы Graphisoft, а требует установленных Archicad и Tapir.

Archicad, Graphisoft и связанные обозначения — товарные знаки Graphisoft SE.

## Сценарии сообщества

Пакеты `.nlscenario` в каталоге пишут их авторы. Лицензия на сценарий указывается в его
манифесте (`license`), по умолчанию — «все права у автора, использование разрешено».
NordLabAI не проверяет содержимое сценариев и не отвечает за их поведение.
