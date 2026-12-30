# StreamVeil Live

Copyright 2026 ShiroKSH. StreamVeil Live is available under the GNU Affero General Public License, version 3. Source and build instructions are at https://github.com/ShiroKSH/streamveil-live.

## Telephone numbering

The local calling code and national length table is derived from [libphonenumber v9.0.46](https://github.com/google/libphonenumber/blob/v9.0.46/resources/PhoneNumberMetadata.xml), Copyright (C) 2009 The Libphonenumber Authors, Apache-2.0. StreamVeil Live combines territories sharing a calling code into a length bitset. It does not include subscriber data.

## Models

The second detector uses the unmodified [real and anime YOLO11n model](https://huggingface.co/Perfectfox256/hotscreen-detection-models/tree/8134f9ea866820684cdb9f022a5ce3d306bed0a2/yolo-07-2025) from HotScreen by Perfectfox256, AGPL-3.0. StreamVeil Live learns its own calibration for overlapping detections.

The text detector and reader use unmodified PaddlePaddle [PP-OCRv5 mobile detection](https://huggingface.co/PaddlePaddle/PP-OCRv5_mobile_det_onnx/tree/e6f4fa85f00e168c862bc462aebca69eef9b3d3d) and [Cyrillic text recognition](https://huggingface.co/PaddlePaddle/cyrillic_PP-OCRv5_mobile_rec_onnx/tree/2cef88145434beb8afa9dd82d77d799eb1ad7b29) models under Apache-2.0. StreamVeil Live folds the recognition dictionary into a lookup table.

The StreamVeil Live blood detector starts from [TorchVision MobileNetV3 Small](https://pytorch.org/vision/stable/models/generated/torchvision.models.mobilenet_v3_small.html). It uses part of the backbone, a new decoder and a presence classifier. Training modifies all retained layers. See the included TorchVision BSD 3-Clause license.

The Nevermore 2.0 Real Big detector is by [Kinky Raven](https://subcontrol.kinkyraven.com). Unmodified [model and documentation](https://huggingface.co/kinkyrvn/nevermore/tree/4073646a040264b7a9dd14d973d90d2aa03fdbee) under AGPL-3.0. The detector is based on Ultralytics YOLO26.

[MobileNetV3 Large](https://huggingface.co/timm/mobilenetv3_large_100.ra_in1k) by Ross Wightman and timm contributors is distributed under Apache-2.0. The [ONNX conversion](https://huggingface.co/onnx-community/mobilenetv3_large_100.ra_in1k/tree/ded3e24c1c5a7972b79cf589903e00353a253217) is unmodified. StreamVeil Live uses a separate learned linear classifier on its output.

An additional check for ambiguous illustrations uses [Anime Rating](https://huggingface.co/deepghs/anime_rating/tree/46be80bfe01a415efa5aa7c025528cac82a8b88a/mobilenetv3_sce_dist) by DeepGHS. The MobileNetV3 SCE Dist ONNX model is unmodified. Copyright 2023 DeepGHS, MIT.

The full-frame check uses [Image Safety Classifier XS](https://huggingface.co/OwenElliott/image-safety-classifier-xs/tree/2b33625727f94d117e9896bec2521d8fa030caa2), copyright 2026 Owen Elliott, MIT. The original ONNX model uses SwiftFormer under Apache-2.0.

## Training data

StreamVeil Live uses features computed from the following datasets. No source frames or test footage are distributed.

1. [Open Images 180x180](https://huggingface.co/datasets/duchema/open-images-100k-180x180) and [Open Images](https://storage.googleapis.com/openimages/web/download_v7.html) from Google. Credit for images belongs to the respective photographers, [CC BY 2.0](https://creativecommons.org/licenses/by/2.0/). Bounding box annotations are [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Training uses rescaled images, crops and simulated player borders.
2. [Anime Icons](https://huggingface.co/datasets/LiXiY/Anime_Icons) by LiXiY, Apache-2.0. Images are resized.
3. [PigBench](https://huggingface.co/datasets/jonaden/pig-detection-and-tracking) by Jonathan Henrich, Christian Post, Maximilian Zilke, Parth Shiroya, Emma Chanut, Amir Mollazadeh Yamchi, Ramin Yahyapour, Thomas Kneib and Imke Traulsen. [Benchmarking pig detection and tracking under diverse and challenging conditions](https://doi.org/10.1016/j.compag.2025.111264), [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Training uses rescaled frames and crops.
4. [FBAnimeHQ](https://huggingface.co/datasets/skytnt/fbanimehq) by SkyTNT, marked [CC0](https://creativecommons.org/publicdomain/zero/1.0/) by the dataset publisher. Training uses rescaled frames and crops.

5. [The Metropolitan Museum of Art Open Access](https://www.metmuseum.org/about-the-met/policies-and-documents/open-access) supplied 525 public-domain art images and metadata under CC0. StreamVeil Live uses resampled views and image-level labels. The source repository lists the object identifiers.
6. [BloodshotNet Dataset](https://huggingface.co/datasets/petre-bit/BloodshotNet-Dataset/tree/509fc2c32e3d36dd4c2d66c0719dfc28a1b9b819) compiled by Bit Studio, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). StreamVeil Live resizes and augments images, rasterizes labels and removes exact duplicates. The collection credits the following contributors.

- [blood-3pyjx, blood_segmentation](https://universe.roboflow.com/blood-3pyjx/blood_segmentation/dataset/1)
- [orkun-lpkdc, blooddetection-j2wid](https://universe.roboflow.com/orkun-lpkdc/blooddetection-j2wid/dataset/3)
- [yasins-workspace-qbvyv, cars-cars-cars-gh8ga](https://universe.roboflow.com/yasins-workspace-qbvyv/cars-cars-cars-gh8ga/dataset/1)
- [harsha-cujyl, crime-data-st](https://universe.roboflow.com/harsha-cujyl/crime-data-st/dataset/1)
- [md-hasibul-islam, danger-place-detection](https://universe.roboflow.com/md-hasibul-islam/danger-place-detection/dataset/4)
- [animal-detection-q3wq1, dress-jhov8](https://universe.roboflow.com/animal-detection-q3wq1/dress-jhov8/dataset/1)
- [my-workspace-ebwf4, flowers-pciqg](https://universe.roboflow.com/my-workspace-ebwf4/flowers-pciqg/dataset/1)
- [forensicvision, forensicvision-du5uz](https://universe.roboflow.com/forensicvision/forensicvision-du5uz/dataset/1)
- [myproject-zxfbp, horror-content-detector-0rv9z](https://universe.roboflow.com/myproject-zxfbp/horror-content-detector-0rv9z/dataset/1)
- [abinavn, kitchen-gt6wi](https://universe.roboflow.com/abinavn/kitchen-gt6wi/dataset/2)
- [quanle-shsvi, movie-ywprp](https://universe.roboflow.com/quanle-shsvi/movie-ywprp/dataset/5)
- [thesis-epiei, passive-and-transfer-stains](https://universe.roboflow.com/thesis-epiei/passive-and-transfer-stains/dataset/2)
- [tasfagvasd, rbrelabel](https://universe.roboflow.com/tasfagvasd/rbrelabel/dataset/4)
- [helmiworkshop-6o1xm, sexual_content-za0gn](https://universe.roboflow.com/helmiworkshop-6o1xm/sexual_content-za0gn)
- [ownfallprincess, two-guo-2](https://universe.roboflow.com/ownfallprincess/two-guo-2/dataset/2)
- [videomoderation, video_modera](https://universe.roboflow.com/videomoderation/video_modera/dataset/1)

7. [WCEBleedGen](https://doi.org/10.5281/zenodo.10156571) by Palak, Harshita Mangotra, Divyansh Nautiyal, Jyoti Dhatarwal and Nidhi Gooel, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). StreamVeil Live resizes and augments endoscopy images and downsamples the corresponding bleeding masks.
8. Public domain works from the [National Gallery of Art, Washington](https://www.nga.gov/artworks/free-images-and-open-access) and [Cleveland Museum of Art](https://www.clevelandart.org/open-access). The [work list](https://github.com/ShiroKSH/streamveil-live/blob/main/training/works.json) records the source image, digest and broad subject label. StreamVeil Live calculates features of resized and transformed works.
9. The [object list](https://github.com/ShiroKSH/streamveil-live/blob/main/training/openimages.csv) and [people and clothing list](https://github.com/ShiroKSH/streamveil-live/blob/main/training/people.csv) identify each Open Images photograph and its split. The photographer credits and original URLs can be looked up by ImageID in the [image metadata](https://storage.googleapis.com/openimages/web/download_v7.html). The same image and annotation licenses as in item 1 apply. StreamVeil Live uses person bounds, resized crops, flips and simulated motion blur. The [artwork subset](https://github.com/ShiroKSH/streamveil-live/blob/main/training/people-art.txt) refers to the museum records in item 8.

## Runtimes

[ONNX Runtime](https://github.com/microsoft/onnxruntime) and ONNX Runtime Web are copyright Microsoft Corporation, MIT. The OBS package includes the Windows DirectML redistributable with its Microsoft license and third-party notices. The Chrome package uses ONNX Runtime Web. The installed OBS Studio runtime is supplied separately by the user.
