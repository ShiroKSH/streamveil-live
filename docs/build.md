# Сборка и проверка

Запускайте команды в PowerShell из корня проекта. Для использования готовых архивов сборка и обучение не требуются.

## Зависимости

В проверенной сборке использовались Windows x64, OBS Studio 32.1.2, Visual Studio 2026 с компонентами C++ и Windows SDK, CMake 4.4, Python 3.13, Node.js 24 и Zig 0.14.1. Для ONNX Runtime нужен аппаратный DirectML в OBS и WebGPU в Chrome.

```powershell
python tools/fetch.py
```

Скрипт загружает семь моделей ONNX, заголовки OBS и зависимости в `.deps`. Восьмая модель копируется из `models/blood.onnx`. Для всех моделей сверяется SHA-256. Для одной платформы можно указать `--target obs` или `--target chrome`. Обучающие данные не нужны.

## OBS

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
cmake --install build --prefix dist --config Release
```

CMake создаёт библиотеку импорта из установленной `obs.dll`. Если OBS установлен в другом месте, передайте путь к папке с `bin` при конфигурации через `-DOBS_ROOT="D:/Apps/obs-studio"`. Путь к зависимостям задаётся через `-DSV_DEPS=...`. Полученная папка `dist/streamveil` готова к установке.

### Тест настоящего видеотракта

Проверка использует libobs, D3D11 и сам фильтр без открытия окна OBS. Устанавливать тестовую сборку в профиль не нужно.

```powershell
$root = $PWD.Path
$obs = "C:\Program Files\obs-studio\bin\64bit"
$oldPath = $env:PATH
Push-Location $obs
try {
    $env:PATH = "$obs;$oldPath"
    & "$root\build\Release\obs_test.exe" "$root\dist\streamveil" "$root\build\frames"
    if ($LASTEXITCODE) { throw "OBS test failed" }
} finally {
    $env:PATH = $oldPath
    Pop-Location
}
```

Тест создаёт изолированную сцену libobs, дважды вызывает добавление фильтра, проверяет отсутствие дубликатов, добавляет слой и проверяет постоянную область и аварийное закрытие. Можно передать третьим аргументом путь к одному кадру RGBA 1280 × 720 без заголовка. В выходную папку запишутся результаты. Для кадра с маской четвёртый аргумент `--alternate` проверяет чередование с белым полем. Аргумент `--switches` сохраняет кадры с разными сочетаниями настроек. Параметр `--record` перемещает тестовую карточку и сохраняет шесть секунд выхода OBS в `motion.rgba` при 30 кадрах в секунду. Файл занимает 663 552 000 байт. Проверьте его командой `python tests/card.py --motion build/card-output/motion.rgba`. Используйте синтетические данные. Для проверки отказа создайте отдельную копию тестовой сборки без модели и передайте третьим аргументом `--broken`.

Для проверки OCR установите Pillow и NumPy в тестовое окружение. `reader.exe` принимает кадры в памяти и возвращает только координаты заливки и время. В тесте используется Segoe UI из Windows.

```powershell
python tests/privacy.py
python tests/privacy.py --small
python tests/screencheck.py --holdout
python tests/screencheck.py --holdout --overlays
python tests/screencheck.py --repetitions
python tests/phones.py --holdout
python tests/qrcodes.py
```

Для QR-кодов и тестовой карточки дополнительно нужен OpenCV из [списка зависимостей](../training/vision-requirements.txt). В `phones.py` включена только проверка телефонных номеров. Флаг `--holdout` выбирает вторую группу из шести шрифтов. Геометрия известна заранее. Тест сравнивает маску с пикселями каждого значения.

Чтобы проверить семь переключателей и QR-коды на выходе OBS, выполните `python tests/card.py --output build/card`. В приведённой выше команде запуска `obs_test.exe` задайте выходную папку `"$root/build/card-output"` и добавьте аргументы `"$root/build/card.rgba" --switches`. После возврата в корень проекта выполните следующую команду.

```powershell
python tests/card.py --capture build/card-output/blur.rgba --switches build/card-output
```

### Адресная строка и телефоны

Создайте тестовый кадр командой `python tests/browserbar.py --output build/wide.rgba`. В примере запуска `obs_test.exe` задайте выходную папку `"$root/build/wide-output"` и добавьте аргументы `"$root/build/wide.rgba" --wide`. Вернувшись в корень проекта, запустите `python tests/browserbar.py --verify build/wide-output`. Проверка сравнит результат с отключённой проверкой мелкого текста и три варианта эффекта при включённой проверке.

Для светлой темы повторите проверку с параметром `--suggestions` в обеих командах Python. Используйте отдельные пути для нового кадра и результатов. Тест проверит 12 адресов с портами, сохранность подписей и отсутствие заливки на двух рядах значков.

Для проверки таблицы кодов нужен [PhoneNumberMetadata.xml из libphonenumber v9.0.46](https://raw.githubusercontent.com/google/libphonenumber/v9.0.46/resources/PhoneNumberMetadata.xml). Сохраните его в `build`. Скрипт проверит SHA-256 перед разбором. Все значения для проверки OCR синтетические.

```powershell
python training/calling_codes.py build/PhoneNumberMetadata.xml --check
python tests/dialling.py build/PhoneNumberMetadata.xml
build/Release/window_test.exe --bench
```

Последняя команда измеряет время проверки видимости окон и число срабатываний. Имена окон и текст чатов не выводятся. Команда `build/Release/window_test.exe --check 1234` проверяет имя программы по указанному PID. Замените 1234 на PID своего клиента. Для проверки системных миниатюр закройте переключатель окон и запустите `build/Release/window_test.exe --preview`. Тест перемещает тестовое окно за пределы экрана, показывает его, перекрывает другим окном и проверяет защиту по PID.

Для проверки переключения в libobs запустите `obs_test.exe` по примеру выше дважды. Третьим аргументом передайте сначала `--switch-display`, затем `--switch-window`. Тест показывает окно с системным классом переключателя и меняет изображение под ним. При захвате монитора проверяется удержание кадра с масками, при захвате окна проверяется непрерывное обновление. В конце тест закрывает весь кадр вручную.

## Chrome

```powershell
npm.cmd ci --ignore-scripts
npm.cmd run build
npm.cmd test
```

Сборка использует `zig` из PATH. Можно указать полный путь в `$env:ZIG`. Переменные `SV_DEPS` и `SV_EXTENSION` задают папки зависимостей и расширения. По умолчанию расширение находится в `dist/chrome`. Загрузите эту папку в Chrome.

Тесты Node.js запускают скомпилированный WebAssembly и проверяют состав расширения. Страница `tests/render.html` проверяет три режима WebGL 2 по пикселям, включая ориентацию изображения и области за пределами маски. Откройте её с локального статического сервера, обслуживающего папки `tests` и `chrome`.

## Проверить свои фрагменты

Установите зависимости из [training/requirements.txt](../training/requirements.txt) в отдельное окружение Python. Можно использовать готовый локальный ролик или архив PigBench.

```powershell
python tests/evaluate.py --video clip.mp4 --start 10 --seconds 5
python tests/evaluate.py --pigbench corpus/pig.zip
```

Скрипт передаёт уменьшенные кадры в `probe.exe` и сохраняет в памяти только время обработки и счётчики. Для нового клипа можно задать `--threshold 0.28`, `--strict` и `--no-scene`. Для изображений PigBench история между примерами очищается.

## Сравнить модели

После [подготовки данных](../training/README.md) запустите проверки с теми же файлами для обеих сборок. Пути к другой версии задают `--probe` и `--data`. В каждом запуске проверяется только визуальный фильтр. Маска 128 выбирает кровь, 1087 включает зоны тела и второй детектор. Без аргумента `--categories` используется стандартный набор.

```powershell
$cache = "corpus/experiments"
python tests/benchmark.py corpus $cache blood scope scope-player one-panel two-panels --categories 128
python tests/benchmark.py corpus $cache works insets --categories 1087
python tests/benchmark.py corpus $cache fauna neutral pigs pets art-control animal clothes other
```

## Упаковка

```powershell
python tools/package.py --setup
```

Упаковка проверяет список файлов, совпадение исходников Chrome с собранной папкой, хеши моделей и целостность ZIP. В `dist` появятся оба архива, помощник Chrome для Windows x64 и `SHA256SUMS.txt`. Параметр `--setup` требует компилятор `csc.exe` из .NET Framework 4 и встраивает в EXE проверяемую копию архива Chrome. Для сборки только архивов опустите этот параметр. Сверить хеш скачанного файла можно командой `Get-FileHash -Algorithm SHA256 .\StreamVeil-Live-0.2.5-Chrome.zip`.
