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

Тест создаёт изолированную сцену libobs, дважды вызывает добавление фильтра, проверяет отсутствие дубликатов, добавляет слой и проверяет постоянную область и аварийное закрытие. Можно передать третьим аргументом путь к одному кадру RGBA 1280 × 720 без заголовка. В выходную папку запишутся результаты. Для кадра с маской четвёртый аргумент `--alternate` проверяет чередование с белым полем. Аргумент `--switches` сохраняет кадры с разными сочетаниями настроек. Используйте синтетические данные. Для проверки отказа создайте отдельную копию тестовой сборки без модели и передайте третьим аргументом `--broken`.

Для проверки OCR установите Pillow и NumPy в тестовое окружение. `reader.exe` принимает кадры в памяти и возвращает только координаты заливки и время. В тесте используется Segoe UI из Windows.

```powershell
python tests/privacy.py
python tests/privacy.py --small
```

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

## Упаковка

```powershell
python tools/package.py
```

Упаковка проверяет список файлов, совпадение исходников Chrome с собранной папкой, хеши моделей и целостность ZIP. В `dist` появятся оба архива и `SHA256SUMS.txt`. Сверить хеш скачанного файла можно командой `Get-FileHash -Algorithm SHA256 .\StreamVeil-0.2.0-Chrome.zip`.
