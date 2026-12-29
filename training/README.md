# Обучение StreamVeil

Все веса входят в сборки. Обучение для запуска не требуется. Сырые изображения, видео и кэш признаков не входят в репозиторий. Источники и условия использования указаны в [NOTICE](../NOTICE.md).

## Кровь и уточнение областей в v0.2.0

Детектор крови основан на MobileNetV3 Small с двумя выходами. Первый оценивает наличие крови в кадре. Второй строит карту 40 × 24. Обучаются все сохранённые слои и новые выходы. Разметка взята из [BloodshotNet](https://huggingface.co/datasets/petre-bit/BloodshotNet-Dataset). В данных есть изображения травм. В проверочной части 1 176 кадров, в валидационной 3 517, в обучающей 18 636 после удаления точных дублей. Порядок приоритета при удалении дублей такой же.

К обучению добавлены 6 400 фотографий Open Images, 600 кадров тренировочной части PigBench и 2 000 рисунков Anime Icons. Это предполагаемые отрицательные примеры без ручной проверки каждого изображения. Использованы 18 эпох с изменением масштаба, положения, яркости и цвета. По валидационной части выбрана 13-я эпоха. Итоговый файл [blood.onnx](../models/blood.onnx) проверяется по SHA-256 при сборке.

Коэффициенты [exposure.h](../core/exposure.h) определяют, когда два детектора согласны насчёт одного участка. Для них используются [525 произведений](art.json) из открытой коллекции Метрополитен-музея, по шесть видов каждого. У 284 работ в описании указана обнажённая взрослая фигура, ещё 241 работа служит контролем. Для сравнения используются 3 000 фото Open Images, 487 кадров PigBench и 2 048 изображений Anime Icons. Разделение на обучение и проверку идёт по идентификатору исходника до подгонки коэффициентов. Разные варианты одного произведения остаются вместе.

Музейная метка относится ко всей работе. Она не задаёт точные координаты. Отдельной размеченной коллекции из 100 000 откровенных фотографий взрослых и 100 000 откровенных рисунков нет. Исходные веса Nevermore, HotScreen и моделей OCR не менялись.

### Повторить дополнительное обучение

Проверено на Python 3.13 и RTX 4080 SUPER с CUDA 12.8 и DirectML. Нужна отдельная папка эксперимента. Команда `training.supplement` получает только перечисленные в ней данные и проверяет хеши. Доступность музея и внешних архивов может меняться.

```powershell
python -m venv .venv
$py = ".\.venv\Scripts\python.exe"
& $py -m pip install -r training/vision-requirements.txt
& $py -m pip install torch==2.11.0 torchvision==0.26.0 --index-url https://download.pytorch.org/whl/cu128
& $py tools/fetch.py --target models
& $py -m training.supplement corpus
& $py -m training.supplement corpus --verify-only
& $py training/blood_data.py corpus
& $py training/blood_data.py corpus --negatives
& $py training/blood.py corpus
& $py training/blood.py corpus --export corpus/blood.onnx
& $py training/exposure.py corpus --models .deps --out corpus/exposure.h
& $py training/alphabet.py corpus/read-inference.yml corpus/alphabet.h
```

Файл `alphabet.h` получается из словаря модели распознавания. Таблица переводит символы в ограниченный алфавит для поиска шаблонов. Экспериментальные веса и пороги следует сравнить с контрольными примерами до включения в сборку. При замене весов измените хеш в `tools/fetch.py` и порог в `core/blood.c`. Вычисления с плавающей точкой и случайные преобразования могут дать другой результат.

## Классификаторы контекста

Следующие команды воспроизводят только [calibration.h](../core/calibration.h) и [character.h](../core/character.h).

### Данные

| Источник | Объём | Что учит различать |
| --- | ---: | --- |
| [Open Images](https://huggingface.co/datasets/duchema/open-images-100k-180x180) | 100 000 фото | Обычная фотография |
| [FBAnimeHQ](https://huggingface.co/datasets/skytnt/fbanimehq) | 100 000 рисунков из первых 10 архивов | Рисованный персонаж |
| [Anime Icons](https://huggingface.co/datasets/LiXiY/Anime_Icons) | 100 000 иллюстраций | Рисованная графика |
| [PigBench](https://huggingface.co/datasets/jonaden/pig-detection-and-tracking) | 2 431 тренировочный кадр | Свиньи целиком и крупным планом |
| [Open Images с разметкой объектов](https://storage.googleapis.com/openimages/web/download_v7.html) | 128 дополнительных фотографий свиней | Животные в окнах видеоплееров |

Метка стиля определяется по источнику. Она ничего не говорит о возрасте персонажа и наличии откровенного контента. В этих данных нет отдельной проверенной разметки наготы для переобучения детектора. Открытые наборы могут содержать чувствительные материалы. См. [источники и условия использования](../NOTICE.md).

В PigBench используются кадры и фрагменты с животными. Для окон плеера добавлены 4 096 вариантов с животными и 8 192 с обычными фотографиями. В обучении участвуют 128 фото из части `test` Open Images. Их нельзя использовать для оценки качества. В проверке животных используются отдельные части `validation` Open Images и `test` PigBench.

### Повторить обучение на Windows

Нужны 64-разрядный Python 3.13, видеокарта с DirectML и около 55 ГБ свободного места для исходных данных и признаков. Команды запускаются из корня проекта в PowerShell. Загрузка обучающих данных выполняется только командой `training.acquire`. Она проверяет SHA-256 по [списку файлов](sources.json).

```powershell
python -m venv .venv
$py = ".\.venv\Scripts\python.exe"
& $py -m pip install -r training/requirements.txt
& $py tools/fetch.py --target models
& $py -m training.acquire corpus
& $py -m training.acquire corpus --verify-only

$parts = @("train", "val", "test", "photos")
$parts += 0..12 | ForEach-Object { "icons-{0:D2}" -f $_ }
$parts += 0..9 | ForEach-Object { "figures-{0:D2}" -f $_ }
& $py training/encode.py corpus .deps/mobile.onnx @parts
& $py training/windows.py corpus .deps/mobile.onnx
& $py training/fit.py corpus core/calibration.h
& $py training/characters.py corpus core/character.h
```

MobileNetV3 на GPU извлекает 1 000 признаков на пример. На CPU обучаются логистическая регрессия для трёх классов и линейный классификатор с логистической функцией потерь для рисованных персонажей. Обе таблицы квантуются до 16 бит. Разные версии драйверов могут дать немного разные коэффициенты.

`characters.py` сначала проверяет разделение стилей на последних 10 000 примеров каждого класса и затем переобучает модель на всех данных. Эта проверка не измеряет качество обнаружения наготы.

После проверки весов и пересборки можно удалить выделенную под эксперимент папку `corpus`. В ней находятся архивы, изображения и промежуточные признаки. Они не входят в Git и установочные пакеты.
