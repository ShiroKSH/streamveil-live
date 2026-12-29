# StreamVeil

Copyright 2026 ShiroKSH. StreamVeil is available under the GNU Affero General Public License, version 3. Source and build instructions are at https://github.com/ShiroKSH/streamveil.

## Models

The Nevermore 2.0 Real Big detector is by [Kinky Raven](https://subcontrol.kinkyraven.com). Unmodified [model and documentation](https://huggingface.co/kinkyrvn/nevermore/tree/4073646a040264b7a9dd14d973d90d2aa03fdbee) under AGPL-3.0. The detector is based on Ultralytics YOLO26.

[MobileNetV3 Large](https://huggingface.co/timm/mobilenetv3_large_100.ra_in1k) by Ross Wightman and timm contributors is distributed under Apache-2.0. The [ONNX conversion](https://huggingface.co/onnx-community/mobilenetv3_large_100.ra_in1k/tree/ded3e24c1c5a7972b79cf589903e00353a253217) is unmodified. StreamVeil uses a separate learned linear classifier on its output.

An additional check for ambiguous illustrations uses [Anime Rating](https://huggingface.co/deepghs/anime_rating/tree/46be80bfe01a415efa5aa7c025528cac82a8b88a/mobilenetv3_sce_dist) by DeepGHS. The MobileNetV3 SCE Dist ONNX model is unmodified. Copyright 2023 DeepGHS, MIT.

The full-frame check uses [Image Safety Classifier XS](https://huggingface.co/OwenElliott/image-safety-classifier-xs/tree/2b33625727f94d117e9896bec2521d8fa030caa2), copyright 2026 Owen Elliott, MIT. The original ONNX model uses SwiftFormer under Apache-2.0.

## Training data

StreamVeil uses features computed from the following datasets. No source frames or test footage are distributed.

1. [Open Images 180x180](https://huggingface.co/datasets/duchema/open-images-100k-180x180) and [Open Images](https://storage.googleapis.com/openimages/web/download_v7.html) from Google. Credit for images belongs to the respective photographers, [CC BY 2.0](https://creativecommons.org/licenses/by/2.0/). Bounding box annotations are [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Training uses rescaled images, crops and simulated player borders.
2. [Anime Icons](https://huggingface.co/datasets/LiXiY/Anime_Icons) by LiXiY, Apache-2.0. Images are resized.
3. [PigBench](https://huggingface.co/datasets/jonaden/pig-detection-and-tracking) by Jonathan Henrich, Christian Post, Maximilian Zilke, Parth Shiroya, Emma Chanut, Amir Mollazadeh Yamchi, Ramin Yahyapour, Thomas Kneib and Imke Traulsen. [Benchmarking pig detection and tracking under diverse and challenging conditions](https://doi.org/10.1016/j.compag.2025.111264), [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Training uses rescaled frames and crops.
4. [FBAnimeHQ](https://huggingface.co/datasets/skytnt/fbanimehq) by SkyTNT, marked [CC0](https://creativecommons.org/publicdomain/zero/1.0/) by the dataset publisher. Training uses rescaled frames and crops.

## Runtimes

[ONNX Runtime](https://github.com/microsoft/onnxruntime) and ONNX Runtime Web are copyright Microsoft Corporation, MIT. The OBS package includes the Windows DirectML redistributable with its Microsoft license and third-party notices. The Chrome package uses ONNX Runtime Web. The installed OBS Studio runtime is supplied separately by the user.
