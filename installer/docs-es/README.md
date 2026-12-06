# NordLabAI

Asistente de IA dentro de Archicad 27–30: chat del proyecto, catálogo de comandos de Archicad,
paletas de escenarios, documentos y registro de acciones.

![Paleta de NordLabAI](docs/app-preview.png)

> Estado del proyecto — [`PROJECT_STATE.md`](PROJECT_STATE.md) ·
> estado del sitio del catálogo — [`docs/site-state.md`](docs/site-state.md) ·
> notas de la versión — [`docs/release-notes-1.2.0.md`](docs/release-notes-1.2.0.md)

## Qué hace

- **Chat del proyecto** en cuatro modos: Preguntar (solo lectura), Plan (plan de pasos), Crear
  (desarrollo de escenarios), Agente (ejecución de comandos). Hasta 50 pasos por turno.
- **Catálogo de 832 comandos de Archicad** con esquemas de entrada y salida, ejemplos y etiquetas
  RU/EN/ES/DE.
- **Escenarios** — operaciones repetibles con parámetros y su propia paleta; ejecución de prueba,
  tabla, selección, intercambio de paquetes `.nlscenario`.
- **Documentos** — PDF, Excel, Word, PowerPoint, imágenes; tablas en CSV.
- **Registro y recetas** — qué se ha ejecutado ya, con qué parámetros y cómo terminó.
- **Ayuda dentro de Archicad** — menú «Ayuda» con la guía completa y búsqueda por secciones.
- **Los enlaces y las rutas del chat son clicables**: una URL se abre en el navegador y una ruta,
  en el Explorador.

## Requisitos

| Qué | Para qué |
|---|---|
| Windows 10/11 x64 | el complemento está compilado para Windows |
| Archicad 27, 28, 29 o 30 | una compilación `.apx` propia para cada versión |
| Clave de modelo | DeepSeek u otro proveedor compatible con OpenAI |

## Instalación

Instalador listo: `installer\out\NordLabAI-Setup-<versión>.exe` (se genera con
`tools\build-installer.ps1`). Detecta qué versiones de Archicad están instaladas y en qué idioma,
y lanza el paquete correspondiente a ese idioma (ruso, inglés, alemán o español). Instalación
desatendida: `NordLabAI-Setup-<versión>.exe /quiet`.

También se pueden instalar los paquetes directamente: `NordLabAI-<versión>-ru.msi`,
`NordLabAI-<versión>-en.msi`, `NordLabAI-<versión>-de.msi` o `NordLabAI-<versión>-es.msi` — por ejemplo, para
un despliegue mediante directivas de grupo (GPO). El asistente instala los archivos en
`C:\Program Files\NordLabAI\` y registra el complemento en cada versión de Archicad encontrada; se
necesitan derechos de administrador. Después de la instalación: Archicad → menú **NordLab AI** →
«Ajustes» → proveedor, clave, «Comprobar».

El instalador no toca los datos del usuario (`%APPDATA%\NordLabAI`, `Documentos\NordLabAI`).

## Dónde trabaja la IA

NordLab → Settings → **Dónde trabaja la IA** ofrece cuatro opciones: **suscripción de Claude** (el
botón «Conectar con Claude» abre la extensión NordLab en Claude Desktop; pulse Instalar allí y
escriba en un chat **nuevo**), **clave API propia** (chat en la paleta), **otro programa de IA**
(ajustes MCP listos para Claude Code, Cursor, VS Code, Windsurf, LM Studio) y **aún no lo sé**.

Lo más sencillo para cualquier programa de IA que pueda ejecutar comandos en el equipo: pedirle
«lee `C:\Program Files\NordLabAI\docs\ai-setup.md` y conecta NordLab», instrucciones paso a paso
para la IA. Los programas distintos de Claude Desktop necesitan Node.js 22+ LTS. Windows puede
avisar de un editor desconocido: el instalador aún no está firmado.

## Compilación desde el código fuente

Se necesita: CMake 3.16+, Visual Studio 2022 (conjuntos de herramientas **v142** y **v143**),
Python 3.12 y el API Development Kit de la versión correspondiente de Archicad.

```powershell
# catálogo de comandos (no se guarda en git, se genera a partir de la documentación de Tapir)
python tools\fetch_catalog.py --tag 2.1.0

# una versión (Archicad 27) en plugins\NordLabAI.apx + catálogo + licencias
powershell -ExecutionPolicy Bypass -File tools\build.ps1

# todas las versiones 27–30 en dist\<ver>\NordLabAI-<ver>.apx
powershell -ExecutionPolicy Bypass -File tools\build-all.ps1
powershell -ExecutionPolicy Bypass -File tools\build-all.ps1 -Only 27,28

# instalador
powershell -ExecutionPolicy Bypass -File tools\build-installer.ps1
```

Puntos que no se deben perder:

- **v142** para DevKit 27/28 y **v143** para 29/30; al cambiar el conjunto de herramientas se borra
  la caché de compilación.
- **C++20** para 29/30 (GSRoot) y C++17 para 27/28.
- El DevKit 30.3000 no tiene `CompileResources.py` — se toma de 29 (variable
  `AC_RESOURCE_COMPILER`).
- **Los recursos se recompilan de forma forzada** en cada compilación: de lo contrario, en el
  `.apx` queda un menú antiguo o una página de paleta antigua.

## Comprobaciones

```powershell
python tools\test_all.py      # 45 comprobaciones sin Archicad
python tools\live_checks.py   # comprobaciones sobre un proyecto real mediante la API JSON de Archicad
```

`test_all.py` comprueba los artefactos de compilación, el catálogo y las etiquetas, las recetas,
los escenarios, la sintaxis de las páginas, los conjuntos de node (`check_scenario_vars.js`,
`check_journal.js`, `check_command_labels.js`, `check_unsafe.js`), la ausencia de BOM en los JSON
distribuidos y los archivos de licencia.

## Estructura

```
CMakeLists.txt          compilación del complemento
src/                    C++: menú, paletas, puente JS, chat, motor de comandos integrado, documentos, escenarios, registro
RFIX/                   paletas HTML (app, settings, commands, scenario, help), kit de UI, recursos
RINT/NordLabAI.grc      menú y descripciones de las paletas
catalog/                catálogo de comandos generado (no se guarda en git)
dist/<ver>/             archivos .apx compilados por versión de Archicad
installer/              proyecto WiX del MSI y script de registro
tools/                  compilación, catálogo, etiquetas, pruebas, empaquetado de escenarios, instalador
docs/                   conocimiento, especificaciones, estado, notas de la versión
```

## Datos y carpetas

| Qué | Dónde |
|---|---|
| Ajustes | `%APPDATA%\NordLabAI\settings.json` |
| Espacios de trabajo y registro | `%APPDATA%\NordLabAI\workspaces.jsonl`, `<espacio de trabajo>\.nordlab\` |
| Escenarios, adjuntos, exportaciones, papelera | `Documentos\NordLabAI\` |

## Licencia

MIT — véase [`LICENSE`](LICENSE). Componentes de terceros y sus avisos —
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md): Tapir Additional JSON Commands Add-On
(MIT, Enzyme APD), RapidJSON (MIT, Tencent), condiciones aparte del Archicad API Development Kit.
