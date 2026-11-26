# Работа в ScalpelAssist / AbiComm

Сначала прочитать [PROJECT_CONTEXT.md](PROJECT_CONTEXT.md). Дата фактической проверки этой памятки: 2026-11-26. Пути, PID, доступность MCP и состояние игры необходимо перепроверять в новой сессии.

## Каталоги и действующий продукт

Корень рабочего пространства — каталог с этим файлом. **Исходники приложения находятся во вложенном `ScalpelAssist-AbiComm/`**, а не рядом с этим файлом. Все команды ниже выполняются из вложенного каталога.

Не путать внешний `driver.c` и внутренний `ScalpelAssist-AbiComm/driver.c`: в обоих каталогах есть драйверные артефакты. Перед изменениями выяснить, какой проект и путь реально используются. Исправления ESP и меню не требуют пересборки/перезагрузки драйвера.

Действующий комплект: `ScalpelAssist-AbiComm/dist/`. Основное меню — `dist/ScalpelControl.exe`, клиент — `dist/ScalpelAssist.exe`. Рядом должны лежать `esp.ini` и три WebView2 DLL. Исторические каталоги `dist-next`, `dist-esp-camera`, `dist-esp-stable`, `bin/x64/esp-check` — промежуточные сборки; не запускать их по привычке.

## Как работать

- Ответы по-русски, первая строка `Lunyx:`, кратко, с точным результатом и проверками.
- Учитывать текущую просьбу: последнее указание по реализации ESP — делать самому. Модель и делегирование не выбирать из старых сообщений автоматически.
- Сначала читать актуальные файлы; агенты работали в общем checkout. Не затирать параллельные изменения и не восстанавливать старые версии целиком.
- Чтение игровых данных в приложении идёт через существующий `KernelMemoryReader` / AbiComm. Не заменять его другим backend без задачи.
- Новые оффсеты подтверждать на закреплённом бинарнике и живым чтением; результаты IDA `get_bytes` — статические байты, не память работающей игры.
- Не выдавать синтетические данные за живые и не объявлять визуальную плавность проверенной по одному счётчику успешных снимков.
- Не завершать игру или активную ракетную сессию ради замены EXE. У меню есть штатная остановка; при занятом EXE собирать в отдельный каталог.
- Не запускать mapper/загрузчик драйвера как часть проверки ESP: в выполненных проверках использовался уже загруженный драйвер.

## Сборка клиента

Установлены Visual Studio 2026 Community, MSVC v145, Windows SDK 10.0.26100.0. C++20, Release x64, `/W4 /WX`. Отсутствие `cl.exe` в обычном PATH не означает отсутствия компилятора.

```powershell
Set-Location 'C:\Users\shsh\Desktop\ScalpelAssist-AbiComm\ScalpelAssist-AbiComm'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.Component.MSBuild Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$msbuild = Join-Path $vs 'MSBuild\Current\Bin\MSBuild.exe'
& $msbuild .\ScalpelAssist.vcxproj /m /t:Build /p:Configuration=Release /p:Platform=x64 "/p:OutDir=$pwd\dist-check\" /nologo
if ($LASTEXITCODE -ne 0) { throw 'Client build failed' }
```

`build.ps1 -Target client` тоже работает, но кладёт клиент в `bin/x64/speed1000/`, **не в dist**. `build.ps1` без параметра выбирает `all`, включая драйвер и mapper — для обычной работы с клиентом это лишнее.

## Сборка меню

```powershell
.\build-menu.ps1 -OutputDirectory "$pwd\dist-check"
```

Меню — C#/.NET Framework 4.x + WinForms WebView2. HTML/CSS/JS из `src/menu/` встраиваются ресурсами при сборке: простого редактирования HTML недостаточно для обновления готового EXE. Скрипт использует системный Framework64 csc.exe; WebView2 SDK кэшируется в `%LOCALAPPDATA%\ScalpelAssist\SDK\1.0.4370.26`. WebView2 Runtime был установлен. Пакет требует `Microsoft.Web.WebView2.Core.dll`, `Microsoft.Web.WebView2.WinForms.dll`, `WebView2Loader.dll`.

После успешных проверок переносить согласованные клиент, меню, DLL и конфиг в `dist`, когда соответствующие файлы не заняты. Не терять настройки из действующего `esp.ini`.

## Проверки и запуск

```powershell
.\dist-check\ScalpelAssist.exe --self-test
.\dist-check\ScalpelAssist.exe --esp-check
.\dist-check\ScalpelAssist.exe --esp 5
```

- `--self-test`: регрессии математики, выборки, ESP и fixture-проверки; не считать тестом наведения на реальную цель. Внутри есть проверки драйверной записи на собственной выделенной fixture-памяти, поэтому это не исключительно чистая математика.
- `--memory-self-test`: проверки обычного reader на собственной памяти.
- `--kernel-memory-self-test`: существующая проверка AbiComm на собственной памяти, включая запись fixture; для неё нужен драйвер.
- `--memory-check`: заголовок и соответствие сборки игры.
- `--esp-check`: реальный read-only снимок сущностей, вывод классов и координат.
- `--esp N`: только read-only ESP на N секунд, без ассиста; N от 1 до 600. Скопировать актуальный `esp.ini` рядом с тестовым EXE.
- `--assist N`: полный клиент, включая ESP, горячие клавиши и Scalpel guidance. Это режим с вводом/записью при активации наведения.
- `dist/ScalpelControl.exe --start-assist`: меню автоматически запускает полный клиент на 600 секунд после готовности HTML bridge. Кнопка Stop и логи остаются под контролем меню.
- F8 — запуск выбранной управляемой ракеты по выбранной цели. Capability боеприпаса проверяется после его появления; сначала выбрать управляемый боеприпас. Ctrl+Alt+F12 — остановка ассиста.
- `run-menu.cmd` вызывает `menu.ps1`, который предпочитает `dist`, если там есть клиент. `run-assist.cmd`/`run-probe.ps1` — старый путь через `bin/x64/speed1000`; не считать его запуском последнего dist.

Не держать два экземпляра ESP: наложенные рамки сами создают визуальные артефакты. Меню использует `Global\ScalpelAssist.Runner` и проверяет процессы `ScalpelAssist`. При замене экземпляра сначала проверить его полный путь и аргументы.

## Диагностика

`dist/captures/*.log` — stderr/события сессии; CSV рядом — замеры. У отдельного запуска логи только там, куда их перенаправили.

Маркеры: `ASSIST_READY`, `ESP_LIVE entities=... projected=...`, `ESP_COMPLETED frames=... projected_frames=... overlay_updates=... retries=... dropped=... catalogs=...`, `ESP_UNAVAILABLE`, `ESP_DISCOVERY_RETRY`, `ASSIST_FRAME_ERROR`.

`overlay_updates=0` при успешных снимках может означать, что игра не foreground. Слой намеренно скрывается при потере фокуса/сворачивании. Нулевой счётчик dropped не доказывает отсутствие видимого мерцания. Пустая таблица FastVehicles не означает отсутствие людей и техники.

## IDA Pro MCP и REA

- Игра: `C:\Program Files (x86)\Steam\steamapps\common\Arma 3\arma3_x64.exe`.
- IDA MCP: `http://127.0.0.1:13337/mcp`; конфигурация плагина: `http://127.0.0.1:13337/config.html`.
- Сначала проверить `server_health` и фактический открытый input. IDA imagebase наблюдался `0x140000000`; живой ASLR base получать через reader, не использовать IDA base для runtime чтения.
- Доступные инструменты обнаруживать через JSON-RPC `tools/list`, затем `tools/call`. В прошлой сессии использованы `server_health`, `find_regex`, `xrefs_to`, `decompile`, `get_bytes`. В `ida-tools.json` лежит сохранённый список, но актуальные схемы запрашивать у сервера.
- `find_regex` со строками SlowVehicles/VerySlowVehicles и узкие xrefs/decompile дали результат. Предыдущий широкий `search_text("fastEntities")` зависал; не повторять долгий запрос вслепую.
- GET `/mcp` может вернуть 405: это не доказывает поломку POST JSON-RPC.
- Skill REA: `C:\Users\shsh\.agents\skills\reverse-engineer-anything\SKILL.md`. Перед применением прочитать skill, нужные references открывать по задаче.
- REA CLI установлен и adapter health проходил. В этой сессии REA-провайдер IDA не подключился из-за регистрации/совместимости; прямой IDA MCP работал. Нельзя считать проблему REA поломкой самого IDA. Не менять версии и регистрацию вслепую.
- Если IDA держит Arma, передавать REA путь **Arma**, а не ScalpelAssist.exe: SHA binding иначе корректно отвергает target.

Минимальный прямой вызов, если инструментов IDA нет в перечне текущей сессии:

```python
import json, urllib.request
payload = {"jsonrpc":"2.0", "id":1, "method":"tools/call",
           "params":{"name":"server_health", "arguments":{}}}
request = urllib.request.Request("http://127.0.0.1:13337/mcp",
    data=json.dumps(payload).encode(), headers={"Content-Type":"application/json"})
with urllib.request.urlopen(request, timeout=10) as response:
    result = json.load(response)
print(result)
```

В завершение сообщать конкретный путь к билду, какие проверки выполнены и что осталось непроверенным. PID и успешные измерения из PROJECT_CONTEXT — исторические наблюдения, не обещание текущего состояния.
