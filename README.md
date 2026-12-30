<p align="center">
  <img src="docs/streamveil.png" alt="" width="76" height="76">
</p>
<h1 align="center">StreamVeil</h1>
<p align="center">English / <a href="README.ru.md">Русский</a></p>

StreamVeil masks selected body regions, blood and private text in a live video feed. Use it on a whole scene in OBS Studio or in a separate window for a Chrome tab. Detection and rendering run locally on the GPU. The filter does not upload frames or write recognized text to a log.

## Download v0.2.3

| Package | Output | GPU backend |
| --- | --- | --- |
| [OBS Studio for Windows x64](https://github.com/ShiroKSH/streamveil/releases/download/v0.2.3/StreamVeil-0.2.3-OBS-Windows-x64.zip) | Filter on a scene or source | DirectML and D3D11 |
| [Chrome extension](https://github.com/ShiroKSH/streamveil/releases/download/v0.2.3/StreamVeil-0.2.3-Chrome.zip) | Processed view of one tab | WebGPU and WebGL 2 |

Both downloads include the models. [Release notes](https://github.com/ShiroKSH/streamveil/releases/tag/v0.2.3) and [SHA-256 checksums](https://github.com/ShiroKSH/streamveil/releases/download/v0.2.3/SHA256SUMS.txt)

> Record a short test before going live. OCR can miss small text, a password without a label or a newly revealed key. Keep critical fields off the shared screen or place a fixed solid mask over them.

## Check before going live

Open the [sample card with fictional values](https://raw.githubusercontent.com/ShiroKSH/streamveil/v0.2.3/docs/privacy-test.png) in Chrome or add it as an image in OBS. Turn on the seven privacy categories and QR masking. All seven values and the QR code should disappear. The left column and the recording timecode should stay visible.

| Input | OBS output |
| --- | --- |
| [![Sample card with a +7 phone number and a test QR code](docs/privacy-test.png)](docs/privacy-test.png) | [![Filtered OBS frame with covered values](docs/privacy-obs.png)](docs/privacy-obs.png) |

## OBS Studio

Tested with OBS Studio 32.1.2 on Windows x64.

1. Close OBS and unzip the Windows package.
2. Copy the `streamveil` folder into `%ProgramData%\obs-studio\plugins\`. The plugin should be at `%ProgramData%\obs-studio\plugins\streamveil\bin\64bit\streamveil.dll`, with `data` and `licenses` next to `bin`. Replace the complete plugin folder when updating.
3. Select the program scene. In Tools choose “StreamVeil, protect current scene”. Repeating the command opens the filters without adding a duplicate. Repeat this step for each scene you broadcast. For a single source, right-click it and add StreamVeil under Filters, Effect Filters.
4. Check the preview and use Refresh status to see the DirectML adapter and analysis time. The frame stays dark until the first check.
5. Assign a StreamVeil blackout shortcut in Settings, Hotkeys. Test the shortcut, private data settings and transitions before streaming.

A scene filter covers its combined video, including layers added later. Other scenes, separate source copies and independent browser windows need their own protection. Avoid filtering both a nested scene and its parent unless you want two passes. To uninstall, remove the filter, close OBS and delete the installed plugin folder.

### Telegram and window switching

OBS covers the entire frame when Telegram or AyuGram is active, visible on a captured display or selected in a visible window capture. It checks executable names and process IDs without inspecting conversations. For a different client, enter its PID from Windows Task Manager. Check the number after restarting the app because Windows can reuse it.

OBS covers the full frame during Alt+Tab, Win+Tab and recognized taskbar previews, then holds the cover for half a second. Turning off “Hide window switching and previews” leaves the separate Telegram and AyuGram setting unchanged. This can expose chat thumbnails. Test with an empty window before going live.

## Chrome

The extension has a Russian interface. Tested in Chrome for Testing 151 on Windows. The manifest requires Chrome 131 or later. Hardware WebGPU and WebGL 2 must be available.

1. Unzip the Chrome package to a folder you can keep.
2. Open `chrome://extensions`, enable Developer mode, click Load unpacked and select the folder containing `manifest.json`. To update, replace the files and reload the extension.
3. Click the extension icon on the tab you want to share. Wait until the new window shows the processed video.
4. Capture only the StreamVeil window on your stream. The original tab stays unfiltered and plays its own audio.
5. Press `F` for video only, `Esc` for controls and Space in video-only mode for blackout. Assign a shortcut at `chrome://extensions/shortcuts` to cover all StreamVeil windows. Repeating that shortcut keeps them covered.

Tab capture starts on demand. Protected video and internal browser pages may be unavailable. The extension stores switches, style, numeric settings and fixed area coordinates in local extension storage. Close the preview to stop capture.

Under “Приватные вкладки”, enable separate checks for Telegram Web, adult sites and listed gambling sites. Only the selected tab's address is checked. Chrome can withdraw address access when you navigate to a different site. If the preview stays covered, click the extension on the source tab again. Tab capture excludes the browser address bar and the Windows task switcher.

## Choose what to hide

| Control in Chrome | What it does |
| --- | --- |
| Зоны тела | Toggle breasts, nipples, female or male genitals, buttocks, male chest and clothing individually. Male chest is off by default. Normal mode requires nearby exposure for clothing. Higher sensitivity can also affect ordinary shirts. |
| Кровь | Toggle localized blood detection. The optional whole-frame graphic violence check also stops when this is off. |
| Проверять галереи и плееры | Check embedded media and monochrome illustrations inside smaller windows. Maintain coverage through short gaps in motion. Requires the sexual scene check and all five primary regions. |
| Приватные вкладки | Cover recognized sites in full. OBS uses visible hostnames and page titles near the top of the frame. Adult and gambling site checks are independent. |
| Мелкий текст вверху кадра | Run a second pass over suggestions at the top of frames wider than 1366 pixels. Keep IP masking on for addresses with ports. This costs additional GPU time. |
| Личные данные | Select passwords and codes, stream keys and tokens, IP addresses, email, phones, long and card numbers, or labeled identity fields. All detected text and off are separate modes. |
| Номера телефонов | Covers patterns such as Russian +7 and 8 prefixes, local numbers and international numbers starting with a plus. Spaces, parentheses and hyphens are supported. Short numbers can be ambiguous. |
| QR-коды | Works independently of text recognition without decoding the contents. Donation codes are hidden by default. To show one, disable QR masking or add it above a filtered source. |
| Постоянная область | Select a rectangle on the preview or enter percentages. OBS offers the same option through the fixed region controls. It stays opaque even with OCR off. |
| Способ скрытия | Select blur, mosaic or solid fill. Private data always receives a solid mask. |

The full-frame sexual content check requires all five primary exposed regions to be enabled. Overlapping enabled categories can still cover the same pixels. The second detector checks ambiguous areas in photos, video and illustrations, including anime. Choose solid fill for an opaque mask.

Defaults are 28% detection threshold, 30% padding and 20 px effect radius. Lowering the threshold increases sensitivity. A reduced model input can lose small details. Protect tiny sources before scaling them down.

## What was measured

The phone filter covered 930 of 936 Russian-format examples on six held-out fonts, up from 854. It also covered 1,004 of 1,008 international examples. These were synthetic values. Partial input and small text can remain visible.

In a 3440 × 1440 OBS test, the filter covered 12 addresses with ports and kept both rows of icons visible. Three toolbar samples were tested at 374 combinations of position and scale with no false masks. All-text mode still covers anything identified as text.

See [evaluation by version](docs/quality.md) and [Twitch restrictions](docs/twitch.md). Twitch prohibits browsing pornographic sites on stream even with a filter.

StreamVeil cannot guarantee compliance with [Twitch Community Guidelines](https://safety.twitch.tv/s/article/Community-Guidelines?language=en_US). It does not interpret speech, age or the context of a broadcast. Buffering adds video latency and busy GPUs may skip incoming frames. An active filter blocks output on processing failure. If OBS cannot load the plugin or the filter is disabled, that source is unprotected.

## Development

- [Build, test and package](docs/build.md) in Russian
- [Detection pipeline and evaluation](docs/quality.md) in Russian
- [Training and data sources](training/README.md) in Russian
- [Changelog](CHANGELOG.md)
- [AGPL-3.0 source license](LICENSE) and [third-party notices](NOTICE.md)
