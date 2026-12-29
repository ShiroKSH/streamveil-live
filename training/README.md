# Обучение классификаторов контекста

Для работы StreamVeil этот шаг можно пропустить. Веса уже лежат в [calibration.h](../core/calibration.h) и [character.h](../core/character.h). Обучение меняет только эти две таблицы коэффициентов. Основной детектор Nevermore и три вспомогательные модели ONNX остаются без изменений.

## Данные

| Источник | Объём | Что учит различать |
| --- | ---: | --- |
| [Open Images](https://huggingface.co/datasets/duchema/open-images-100k-180x180) | 100 000 фото | Обычная фотография |
| [FBAnimeHQ](https://huggingface.co/datasets/skytnt/fbanimehq) | 100 000 рисунков из первых 10 архивов | Рисованный персонаж |
| [Anime Icons](https://huggingface.co/datasets/LiXiY/Anime_Icons) | 100 000 иллюстраций | Рисованная графика |
| [PigBench](https://huggingface.co/datasets/jonaden/pig-detection-and-tracking) | 2 431 тренировочный кадр | Свиньи целиком и крупным планом |
| [Open Images с разметкой объектов](https://storage.googleapis.com/openimages/web/download_v7.html) | 128 дополнительных фотографий свиней | Животные в окнах видеоплееров |

Метка стиля определяется по источнику. Она ничего не говорит о возрасте персонажа и наличии откровенного контента. В этих данных нет отдельной проверенной разметки наготы для переобучения детектора. Открытые наборы могут содержать чувствительные материалы. См. [источники и условия использования](../NOTICE.md).

В PigBench используются кадры и фрагменты с животными. Для окон плеера добавлены 4 096 вариантов с животными и 8 192 с обычными фотографиями. В обучении участвуют 128 фото из части `test` Open Images. Их нельзя использовать для оценки качества. В проверке животных используются отдельные части `validation` Open Images и `test` PigBench.

## Повторить обучение на Windows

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
