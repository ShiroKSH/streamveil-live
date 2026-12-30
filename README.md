<p align="center">
  <img src="docs/streamveil.png" alt="" width="76" height="76">
</p>
<h1 align="center">StreamVeil Live</h1>
<p align="center">English / <a href="README.ru.md">Русский</a></p>

StreamVeil Live helps mask private data, blood and adult content in Twitch streams and recordings. Apply it to a whole scene or one source in OBS Studio, or capture a processed Chrome tab in a separate window. Processing stays on your GPU. The filter does not upload frames or log recognized text.

For interviews, dance videos and Shorts, leave increased sensitivity off. The filter then checks clothing and the surroundings before masking an uncertain detection. See the [evaluation results](docs/quality.md).

[OBS Alt+Tab comparison, 24 s](https://github.com/ShiroKSH/streamveil-live/releases/download/v0.2.5/StreamVeil-Live-0.2.5-OBS-Test.mp4) / [OBS and Chrome v0.2.4 walkthrough](https://github.com/ShiroKSH/streamveil-live/releases/download/v0.2.4/StreamVeil-Live-0.2.4-Demo.mp4) / [Chrome setup for Windows x64](https://github.com/ShiroKSH/streamveil-live/releases/download/v0.2.5/StreamVeil-Live-0.2.5-Chrome-Setup.exe)

> This project is in development. Broadcasters are responsible for what they stream and for following platform rules. The filter can miss content. To the extent allowed by law, the developers provide no warranty and accept no liability for its use. See [license sections 15 and 16](LICENSE).

## Download v0.2.5

| Package | Output | GPU backend |
| --- | --- | --- |
| [OBS Studio for Windows x64](https://github.com/ShiroKSH/streamveil-live/releases/download/v0.2.5/StreamVeil-Live-0.2.5-OBS-Windows-x64.zip) | Filter on a scene or source | DirectML and D3D11 |
| [Chrome setup, EXE](https://github.com/ShiroKSH/streamveil-live/releases/download/v0.2.5/StreamVeil-Live-0.2.5-Chrome-Setup.exe) | Windows x64 setup assistant in Russian | WebGPU and WebGL 2 |
| [Chrome extension, ZIP](https://github.com/ShiroKSH/streamveil-live/releases/download/v0.2.5/StreamVeil-Live-0.2.5-Chrome.zip) | Manual setup from a folder | WebGPU and WebGL 2 |

All packages include the models. [Release notes](https://github.com/ShiroKSH/streamveil-live/releases/tag/v0.2.5) and [SHA-256 checksums](https://github.com/ShiroKSH/streamveil-live/releases/download/v0.2.5/SHA256SUMS.txt)

> Record a short test before going live. OCR can miss small text, a password without a label or a newly revealed key. Keep critical fields off the shared screen or place a fixed solid mask over them.

## Check before going live

Open the [sample card with fictional values](https://raw.githubusercontent.com/ShiroKSH/streamveil-live/v0.2.5/docs/privacy-test.png) in Chrome or add it as an image in OBS. Turn on the seven privacy categories and QR masking. All seven values and the QR code should disappear. The left column and the recording timecode should stay visible.

| Input | OBS output |
| --- | --- |
| [![Sample card with a +7 phone number and a test QR code](docs/privacy-test.png)](docs/privacy-test.png) | [![Filtered OBS frame with covered values](docs/privacy-obs.png)](docs/privacy-obs.png) |

## OBS Studio

Tested with OBS Studio 32.1.2 on Windows x64.

1. Close OBS and unzip the Windows package.
2. Copy the `streamveil` folder into `%ProgramData%\obs-studio\plugins\`. The plugin should be at `%ProgramData%\obs-studio\plugins\streamveil\bin\64bit\streamveil.dll`, with `data` and `licenses` next to `bin`. Replace the complete plugin folder when updating.
3. Select the program scene. In Tools choose “StreamVeil Live, protect current scene”. Repeating the command opens the filters without adding a duplicate. Repeat this step for each scene you broadcast. For a single source, right-click it and add StreamVeil Live under Filters, Effect Filters.
4. Check the preview and use Refresh status to see the DirectML adapter and analysis time. The frame stays dark until the first check.
5. Assign a StreamVeil Live blackout shortcut in Settings, Hotkeys. Test the shortcut, private data settings and transitions before streaming.

A scene filter covers its combined video, including layers added later. Other scenes, separate source copies and independent browser windows need their own protection. Avoid filtering both a nested scene and its parent unless you want two passes. To uninstall, remove the filter, close OBS and delete the installed plugin folder.

### Telegram and window switching

OBS covers the entire frame when Telegram or AyuGram is visible on a captured display or selected in an active window capture. The cover stays in place for half a second after the chat disappears from the display. It checks executable names and process IDs without inspecting conversations. For a different client, enter its PID from Windows Task Manager. Check the number after restarting the app because Windows can reuse it.

During Alt+Tab, Win+Tab and recognized taskbar previews, a display capture holds the last checked frame with its masks. After the switcher closes, the filter waits 160 ms and checks a new frame. The output stays black if no checked frame is available. Game and window captures keep updating when the scene has no display capture.

“Hold the frame while switching windows” works independently of Telegram protection. Turning it off can expose chat thumbnails. Test with an empty window before going live.

## Chrome

The extension has a Russian interface. Tested in Chrome for Testing 151 on Windows. The manifest requires Chrome 131 or later. Hardware WebGPU and WebGL 2 must be available.

1. On Windows x64, run the [setup assistant](https://github.com/ShiroKSH/streamveil-live/releases/download/v0.2.5/StreamVeil-Live-0.2.5-Chrome-Setup.exe). It verifies and unpacks the archive. Click the green button to copy the folder path and open Chrome. The EXE is unsigned. For manual setup, extract the ZIP to a permanent folder and open `chrome://extensions`.
2. Enable Developer mode, click Load unpacked, paste the path and select the folder containing `manifest.json`. [Chrome requires this step](https://developer.chrome.com/docs/extensions/get-started/tutorial/hello-world#load-unpacked). Keep the folder on disk. To update an existing ZIP installation, replace the files in the original folder and reload the extension.
3. Click the extension icon on the tab you want to share. Wait until the new window shows the processed video.
4. Capture only the StreamVeil Live window on your stream. The original tab stays unfiltered and plays its own audio.
5. Press `F` for video only, `Esc` for controls and Space in video-only mode for blackout. Assign a shortcut at `chrome://extensions/shortcuts` to cover all StreamVeil Live windows. Repeating that shortcut keeps them covered.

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

The filter masked 5,040 of 5,040 synthetic phone examples across 12 fonts, including 2,520 at 12, 14 and 16 pixels. Partial input, compression and motion can still expose digits.

After training on 10,000 photo variants, false masks on 556 food and clothing test variants fell from 17 to 0. Three errors remained on 390 other object examples.

In a 3440 × 1440 OBS test, the filter covered 12 addresses with ports and kept both rows of icons visible. Three toolbar samples were tested at 374 combinations of position and scale with no false masks. All-text mode still covers anything identified as text.

See [evaluation by version](docs/quality.md) and [Twitch restrictions](docs/twitch.md). Twitch prohibits browsing pornographic sites on stream even with a filter.

StreamVeil Live cannot guarantee compliance with [Twitch Community Guidelines](https://safety.twitch.tv/s/article/Community-Guidelines?language=en_US). It does not interpret speech, age or the context of a broadcast. Buffering adds video latency and busy GPUs may skip incoming frames. An active filter blocks output on processing failure. If OBS cannot load the plugin or the filter is disabled, that source is unprotected.

## Development

[Pull requests](https://github.com/ShiroKSH/streamveil-live/pulls) with a fix and a regression test are welcome. For [bug reports](https://github.com/ShiroKSH/streamveil-live/issues), include the version, GPU, settings and steps to reproduce. Use fictional examples. Keep private data, chats and explicit material out of public reports.

- [Build, test and package](docs/build.md) in Russian
- [Detection pipeline and evaluation](docs/quality.md) in Russian
- [Training and data sources](training/README.md) in Russian
- [Changelog](CHANGELOG.md)
- [AGPL-3.0 source license](LICENSE) and [third-party notices](NOTICE.md)
