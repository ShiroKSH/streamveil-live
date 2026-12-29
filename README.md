<p align="center">
  <img src="docs/streamveil.png" alt="" width="76" height="76">
</p>
<h1 align="center">StreamVeil</h1>
<p align="center">English / <a href="README.ru.md">Русский</a></p>

StreamVeil detects exposed breasts, nipples, genitals and buttocks in video, photos and illustrations. It blurs, pixelates or covers the affected regions on your GPU. The models run locally. StreamVeil does not upload frames or save them to disk.

## Download v0.1.0

| Download | Where to use it | GPU backend |
| --- | --- | --- |
| [OBS Studio for Windows x64](https://github.com/ShiroKSH/streamveil/releases/download/v0.1.0/StreamVeil-0.1.0-OBS-Windows-x64.zip) | Effect filter on an OBS source or scene | DirectML and D3D11 |
| [Chrome extension](https://github.com/ShiroKSH/streamveil/releases/download/v0.1.0/StreamVeil-0.1.0-Chrome.zip) | A separate window showing the selected tab | WebGPU and WebGL 2 |

Both packages include the models. [Release notes](https://github.com/ShiroKSH/streamveil/releases/tag/v0.1.0) and [SHA-256 checksums](https://github.com/ShiroKSH/streamveil/releases/download/v0.1.0/SHA256SUMS.txt)

> Check a local recording before going live. Detection can miss small images, unusual poses and stylized art. Use a solid fill when details must stay hidden.

## OBS Studio

Tested with OBS Studio 32.1.2 on Windows x64.

1. Close OBS and unzip the Windows package.
2. Copy the `streamveil` folder into `%ProgramData%\obs-studio\plugins\`. The plugin should be at `%ProgramData%\obs-studio\plugins\streamveil\bin\64bit\streamveil.dll`, with `data` and `licenses` next to `bin`.
3. Right-click a source or scene and open Filters. Under Effect Filters, click the plus button and choose StreamVeil.
4. The output stays dark during startup. Click Refresh status to check the DirectML adapter and analysis time.
5. Assign a StreamVeil hotkey in Settings, Hotkeys. Test the blackout before the broadcast.

Only sources with an active filter are covered. A separate copy of the input can still show the original image. To uninstall, remove the filter in OBS, close the app and delete the installed `streamveil` folder.

## Chrome

The extension has a Russian interface. Tested in Chrome for Testing 151 on Windows. The manifest requires Chrome 131 or later. Hardware WebGPU and WebGL 2 must be available.

1. Unzip the Chrome package to a folder you can keep.
2. Open `chrome://extensions`, enable Developer mode, click Load unpacked and select the folder containing `manifest.json`.
3. Click the extension icon on the tab you want to share. Wait until the new window shows the processed video.
4. Capture only the StreamVeil window on your stream. The original tab stays unfiltered and continues to play its own audio.
5. Press `F` for video only, `Esc` for controls and Space in video-only mode for blackout. Assign a shortcut at `chrome://extensions/shortcuts` to cover all StreamVeil windows at once. Repeating that shortcut keeps them covered.

Tab capture starts on demand and is capped at 1920 × 1080 and 60 FPS. Protected video and internal browser pages may be unavailable. Close the preview to stop capture.

## Tuning

| Setting | Default | Effect |
| --- | --- | --- |
| Mask style | Blur | Choose mosaic for blocks or solid fill for an opaque mask |
| Strength | 20 px | Increase if details are visible |
| Padding | 30% | Increase if masks clip the edges of a region |
| Detection threshold | 28% | Lower it for more coverage or raise it for fewer false alarms |
| Whole scene | On | When no local masks are found, strong evidence of sexual or graphic content can cover the entire frame |
| Strict mode | Off | Also targets underwear, covered regions and exposed male chests. This can affect ordinary shirts |

If a shirt triggers the filter, check strict mode first. For tiny videos in a larger layout, apply the filter to the source before shrinking it.

## What was measured

On an RTX 4080 SUPER, the DirectML test produced zero masked frames on 250 PigBench test images, 3,669 Oxford-IIIT Pet photos and the 1,678-frame piglet segment in the reference clip. The main illustration in the reference clip had a mask in 599 of 599 frames. Its smaller copy had one in 571. These checks measure mask presence on specific samples. They do not measure complete coverage or guarantee a safe stream.

The filter analyzes visuals. It does not interpret speech, text, personal data or age. Buffering adds video latency. If the GPU falls behind, the filter can skip incoming frames. On a processing failure, the active filter blocks output. If OBS cannot load the plugin at all or you disable it, the source is unprotected.

## Development

- [Build, test and package](docs/build.md) in Russian
- [Detection pipeline, evaluation method and timings](docs/quality.md) in Russian
- [Training the context classifiers](training/README.md) in Russian
- [Changelog](CHANGELOG.md)
- [AGPL-3.0 source license](LICENSE) and [third-party notices](NOTICE.md)
