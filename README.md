<p align="center">
  <img src="assets/icons/listen-translate.svg" alt="Listen Translate logo" width="128">
</p>

<h1 align="center">Listen Translate</h1>

<p align="center">
  Hear it. Read it. Understand it.
</p>

[![CMake CI](https://github.com/peterjtan/listen-translate/actions/workflows/cmake.yml/badge.svg)](https://github.com/peterjtan/listen-translate/actions/workflows/cmake.yml)

Live captions and translation for whatever your computer is playing, shown in an always-on-top,
semi-transparent "lyrics" window. C++20, with a Slint UI and on-device speech recognition
(Moonshine).

Platforms: macOS 14.2+ and Windows (x64 and ARM64; tested). Linux builds and passes the unit
tests in CI, but the app itself hasn't been run there yet.

<p align="center">
  <img src="docs/demo.gif" alt="Demo of the caption overlay showing English captions and Spanish translations">
</p>

Captured from the app on macOS with scripted captions and translations.
[View a still screenshot](docs/demo.png).

## Download

Sign in to GitHub, open the latest successful [CMake CI run on main](https://github.com/peterjtan/listen-translate/actions/workflows/cmake.yml?query=branch%3Amain),
and choose your platform under **Artifacts**. Builds are available for macOS (Apple silicon),
Windows (x64 and ARM64), and Linux (x64). Extract the entire archive before running the app.
These are CI builds and are subject to GitHub's artifact retention period. The macOS build
is not notarized.

On Windows, install the [Microsoft Visual C++ Redistributable](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist/)
if the runtime is missing. The Linux build targets the Ubuntu version used by CI.

## Build & run

### Windows (x64 and ARM64)

1. In Visual Studio Installer, select **Desktop development with C++** for the x64 compiler,
   CMake, and Ninja. To build the ARM64 target as well, add **MSVC ARM64/ARM64EC build tools**
   under **Individual components**. The first configure also uses `git` to fetch dependencies.
   [Git for Windows](https://gitforwindows.org/)
2. Install the Slint version listed as `SLINT_VERSION` in `CMakeLists.txt`. Match the installer
   and Visual Studio command prompt to the architecture you want to build. [Slint releases](https://github.com/slint-ui/slint/releases)

   | Target | Slint installer | Visual Studio command prompt |
   | --- | --- | --- |
   | x64 (Intel or AMD) | `Slint-cpp-<version>-win64-MSVC-AMD64.exe` | x64 Native Tools Command Prompt |
   | ARM64 (Windows on Arm) | `Slint-cpp-<version>-win64-MSVC-ARM64.exe` | ARM64 Native Tools Command Prompt |

3. In the prompt for your target, change to the folder containing this README. Set `SLINT_DIR`
   to the matching Slint installation and `BUILD_DIR` to `build\x64` or `build\arm64`. To build
   both targets, run the commands once in each prompt with its matching paths.

```powershell
$env:SLINT_DIR="C:\Program Files\Slint-cpp 1.19.1"
$env:BUILD_DIR="build\arm64"
& "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\Launch-VsDevShell.ps1" -Arch arm64
cmake -S . -B "$env:BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$env:SLINT_DIR"
cmake --build "$env:BUILD_DIR"
ctest --test-dir "$env:BUILD_DIR" --output-on-failure
& "$env:BUILD_DIR\bin\listen-translate.exe"
```

On ARM64, the first configure also downloads and builds Moonshine from source (about 2 minutes,
including a 177 MB download). The native ARM64 app recognizes speech about twice as fast as the
x64 app under emulation.

If you see `Perl not found. Will not build manuals.`, you can continue. Curl uses Perl to build
its manuals, and the app builds without it.

### macOS and Linux

You need CMake (3.24+), Ninja, and a C++20 compiler. On macOS, run `brew install cmake ninja`.

```sh
# 1. Configure: read CMakeLists.txt, download dependencies, generate the build files.
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release

# 2. Build: compile and link (only what changed since last time).
cmake --build build

# 3. Run.
open "build/bin/Listen Translate.app" # macOS (or double-click it in Finder)
./build/bin/listen-translate           # Linux
```

On macOS the build makes `Listen Translate.app`, so the app starts without a Terminal window
and macOS asks for system-audio permission for Listen Translate itself. If you run the
executable directly with `"./build/bin/Listen Translate.app/Contents/MacOS/Listen Translate"`,
the permission goes to Terminal.

The **Listen Translate** menu has **Settings…** (⌘+,) and **About Listen Translate**. For macOS
releases, set the release version in `CMakeLists.txt` and pass a new build number with
`-DLISTEN_TRANSLATE_MAC_BUILD_NUMBER=<number>`.

What the configure arguments mean (CMake has no long names for these four options):

| Argument | Stands for | Meaning |
|---|---|---|
| `-S .` | **S**ource directory | Where `CMakeLists.txt` is: `.` is the project root. |
| `-B build` | **B**uild directory | Where generated files, compiled code and the executable go. Ignored by git. |
| `-G Ninja` | **G**enerator | Which build tool CMake writes instructions for. Ninja is fast and works the same on every OS. Leave it out to use `make` instead. |
| `-DCMAKE_BUILD_TYPE=Release` | **D**efine a variable (like Java's `-Dkey=value`) | `Release` = optimized. Use `Debug` to step through code in a debugger. |

Note: `--build` in step 2 is a separate command ("run the build"), not a long form of `-B`.

You only need step 1 once: the settings are saved in `build/`, and later builds re-run the
configure step automatically when `CMakeLists.txt` changes. Repeat it after deleting `build/` or
to change a setting (e.g. switch to `Debug`).

The first launch downloads the speech model (~30 MB for Tiny). On macOS, the system asks for
permission to record system audio.

### Where files are kept

The app is portable: everything it writes goes into a `data` folder next to the executable
(`build/x64/bin/data/` or `build/arm64/bin/data/` on Windows, `build/bin/data/` on Linux, and
`build/bin/Listen Translate.app/Contents/MacOS/data/` on macOS), never into your user profile:

| Path | Contents |
|---|---|
| `data/settings.json` | Settings |
| `data/models/<language>-<model>/` | Downloaded speech models |
| `data/logs/listen-translate.log` | Log of the current run (started fresh on every launch); look here for the details behind an on-screen error |

Move or copy the executable's folder and the settings and models come along. The folder must be
writable.

If you built the app before it moved into `bin/`, copy your existing `data/` folder next to the
new executable to reuse your settings and models. On macOS, this also applies when upgrading
from `listen-translate.app`. Copy its `Contents/MacOS/data/` into
`Listen Translate.app/Contents/MacOS/`.

### Cleaning

| Command | Removes |
|---|---|
| `rm -rf build` | Everything in the build folder, including the data folder (settings, downloaded models). Run the configure command again afterwards. |
| `rm -rf cmake-cache` | The downloaded-dependency cache (like `~/.m2`), including CPM itself; the next configure downloads everything again. |

Hover over the caption window to show its buttons in the top-right corner: settings (gear),
pause/resume (pausing stops listening and clears the captions; resuming reloads the speech
model, about 2 s), and quit (turns red). Hovering a button shows its name. Drag anywhere to move the
window. While the settings window is open, the caption window stops floating above other windows
so it doesn't cover the settings.

**Click a word in the captions** to look it up: a dictionary card opens next to the captions
with the word's pronunciation (IPA, US and UK where known), its translation by your translation
provider (Google or OpenAI Compatible), and its definitions, examples and synonyms by part of
speech. Speaker buttons say the word in a US or UK voice (in the spoken language for other
languages), with Google Translate's voice. Captions keep running during playback. macOS excludes
the app's own sound. Windows tries to exclude it when using the default output and falls back
to ordinary loopback if that fails. With ordinary loopback or on Linux, the word may show up
as a caption. Close the card with × or
Escape; drag its header to move it. Definitions exist only for English (from the free
[Free Dictionary API](https://dictionaryapi.dev), no key needed); for other spoken languages
the card shows the translation and the spoken word.

The **Appearance** tab sets the caption font (Default, Serif, Monospace, Casual: fonts that come
with each OS; Linux has no Casual), the text sizes, and the colors: pick a preset, or open
**More colors** for hex values. Any installed font can be entered on the **Expert** tab.

Settings take effect immediately; there is no Save button. Sliders apply when you let go (or
type a number and press Enter), text boxes when you press Enter or click elsewhere, and
checkboxes and dropdowns right away. Tuning knobs for the speech recognizer and stabilizer
(update interval, stability passes, held-back words, ...) are on the **Expert** tab; the defaults
aim for captions within about 200 ms with moderate flicker.

For translation, **OpenAI Compatible** streams captions through the OpenAI Responses API
(`POST <base URL>/responses`). The prompt asks the model to preserve the wording on screen
where it still fits. The first translation streams as plain text. For a new clause after a
completed translation, the model can send just the new words as an append. A complete
replacement appears in one update. The five most recent finalized source captions provide
context for terminology and references. With
`SPDLOG_LEVEL=debug` the log reports how much shown translation text was still replaced
("Translation flicker"). It works with OpenAI and
any provider offering the Responses API. **Base URL**, **API key**, and **Model** are required.
Enter the model name your provider supports. The Model field shows `gpt-6-luna` as an example.

Both translation providers reuse HTTP connections between requests. After ten minutes, the next
request replaces its thread's session and opens a fresh connection. OpenAI Compatible gives
each request 15 seconds, including the connection and the streamed response. Pausing or
quitting waits for in-flight requests.

**Request fields (JSON)** are added to every request, as the provider documents them, for
example `{"temperature": 0.2}`. The app controls `model`, `instructions`, `input`, `stream`
and the response format.
The default is `{"reasoning": {"effort": "none"}, "store": false, "temperature": 0}`.
It disables reasoning for faster captions and sets a low sampling temperature for more
consistent wording. Remove `reasoning` or `temperature` if your model rejects either field.

Requests put the translation prompt in a `developer` message before the caption. The built-in
prompt is shorter than OpenAI's 1,024-token minimum cacheable prefix for GPT-5.6 and later.

Problems (a missing audio device, a failed translation, an unreadable settings file, ...) appear
as a short message at the top of the caption window for 5 seconds: errors in red, warnings in
amber; click to dismiss early. The technical details are in the log file (see below).

## Tests

On Windows, point `ctest --test-dir` at the target's `BUILD_DIR` from the build instructions
above. The test executable is in `bin/` inside that directory. On macOS and Linux it is
`build/bin/listen_translate_tests`.

```sh
ctest --test-dir build --output-on-failure        # unit tests
RUN_MODEL_TESTS=1 ./build/bin/listen_translate_tests --gtest_filter='MoonshineEndToEnd*'
                                                  # end-to-end with the real model
```

The end-to-end test prints poll latency and two caption-quality numbers:

- **erasure**: words shown and then erased, per word of final text (lower = less flicker;
  Google aims for under 0.2);
- **display delay**: how long a recognized word waited on average before it was shown (lower =
  words appear earlier).

To tune the stabilizer on your own audio, point it at any WAV file: `TEST_WAV=talk.wav
TEST_SECONDS=180 QUIET=1` (`QUIET` hides the caption-by-caption output).
[docs/stabilizer.md](docs/stabilizer.md) explains how it works, with diagrams and examples.

## Code map

| File | What it does |
|---|---|
| `src/main.cpp` | Entry point |
| `src/App.*` | Owns the settings, the pipeline and the windows, and connects them |
| `src/Pipeline.*` | Background thread: audio → recognizer → stabilizer → translator |
| `src/PipelineListener.h` | Interface the pipeline reports results through |
| `src/BlockingQueue.h` | Thread-safe queue used to pass translation requests between threads |
| `src/Stabilizer.*` | Decides which words are locked, tentative or held back (limits flicker) and where caption lines end (one sentence per line); also measures erasure. Explained in [docs/stabilizer.md](docs/stabilizer.md) |
| `src/Settings.*` | Settings with defaults, saved as JSON |
| `src/DataFolder.*` | Finds the `data` folder next to the executable |
| `src/Problems.*` | Reports problems: a short summary on screen, details in the log |
| `src/audio/SystemAudioCapture.*` | System-audio capture, delivered as 16 kHz mono |
| `src/audio/MacSystemAudioTap.*` | macOS only: exposes system audio as an input device miniaudio can record |
| `src/asr/` | Speech recognition interface, Moonshine implementation, model download |
| `src/ui/` | C++ side of the UI, namespace `ui` (like the classes generated from the `.slint` files): `AppWindow` (drives the windows; tells `App` about user actions through handlers it registers), `CaptionBoard` (the caption lines on screen), `CaptionWords` (splits a line into clickable words), `SettingsForm` (settings ↔ settings window, font and color presets) |
| `src/translate/` | Translation interface, Google and OpenAI Compatible (Responses API, through liboai) backends, worker thread |
| `src/dictionary/` | Word lookup: `WordLookup` (background thread: entry, translation, recordings), `DictionaryServices` (dictionaryapi.dev entries and Google Translate's speech), `DictionaryEntry` (what the card shows) |
| `src/audio/SoundPlayer.*` | Plays a spoken word (MP3) with miniaudio |
| `ui/listen_translate_ui.slint` | UI entry point: re-exports the windows and structs C++ uses; compiled (with everything it imports) to `listen_translate_ui.h` at build time |
| `ui/platform_window_generic.slint`, `ui/platform_window_mac.slint` | Plain Slint window and the macOS window with the app menu |
| `ui/overlay/` | Caption window (`overlay.slint`) and its parts: clickable words, icon buttons, problem banner, caption line structs |
| `ui/dictionary/` | Dictionary window (`dictionary_window.slint`), pronunciation buttons, entry structs |
| `ui/settings/` | Settings window (`settings_window.slint`), its row components, font and theme pickers, and the settings struct |
| `ui/icons/` | SVG icons, loaded by name through the `Icons` global (`icons.slint`) and built into the executable |
| `tests/` | GoogleTest unit tests and the end-to-end model test |
| `CMakeLists.txt` | Build settings, dependency versions, and the app targets |
| `cmake/CPM.cmake` | Downloads CPM (the package manager) and sets the `cmake-cache/` download folder |
| `cmake/Dependencies.cmake` | The small libraries: json, magic_enum, spdlog, cpr, utfcpp, miniaudio |
| `cmake/Slint.cmake` | Slint UI toolkit: prebuilt download, or an installed Slint where there is none |
| `cmake/Moonshine.cmake` | Downloads the prebuilt Moonshine library for the current platform |
| `cmake/MoonshineWindowsArm64.cmake` | Builds Moonshine from source, with Microsoft's ARM64 ONNX Runtime |
| `cmake/Tests.cmake` | GoogleTest and the test executable |

### Threads

Each thread owns its own objects and they only talk through buffers and queues, so there are
no shared objects to lock:

- **UI thread** (`App`, `ui::AppWindow`): windows, settings, caption board.
- **Audio thread** (owned by miniaudio): writes captured audio into a lock-free ring buffer
  (miniaudio's `ma_audio_ring_buffer`): no locks, no memory allocation.
- **Pipeline thread** (`Pipeline`): every 100 ms takes the new audio from the ring buffer, gives
  it to the recognizer and reports captions.
- **Translation threads** (`TranslationWorker`): do the HTTP calls, up to 3 at once so new text never waits for an older request. With `SPDLOG_LEVEL=debug`, the log shows how long each translation took and how much of that was the model.

- **Word lookups** (`WordLookup`): each clicked word is looked up with `std::async` (dictionary
  entry, translation, spoken word), so a click never waits; a lookup stops early once a newer
  word is clicked.

Results reach the UI through `PipelineListener`; `App` hands them to the UI thread with
`slint::invoke_from_event_loop` and passes them on to `ui::AppWindow`.

### Audio

Audio capture delivers 16 kHz mono float, the speech model's native format:

- **Windows:** miniaudio's WASAPI process loopback excludes the app's own audio for the default
  source. Miniaudio also captures specific output devices and provides ordinary loopback as a fallback.
- **Linux:** the PulseAudio/PipeWire "Monitor of ..." input device.
- **macOS:** miniaudio can't capture system audio itself, so `MacSystemAudioTap` creates a
  Core Audio process tap wrapped in a private virtual input device, which miniaudio records like
  a microphone. macOS asks for "System Audio Recording" permission the first time.

### Adding a speech or translation engine

Implement `SpeechRecognizer` (or `Translator`) in a new class, then add a `case` to
`createSpeechRecognizer()` (or `createTranslator()`) and a value to the engine enum in
`Settings.h`.

## Conventions

- Classes `PascalCase`, functions and variables `camelCase`.
- Private member variables `m_name`, static variables `s_name`.
- Lambdas capture with `[&]`. A lambda that runs later (e.g. passed to
  `slint::invoke_from_event_loop`) captures `[=, this]` instead: it copies the local values it
  uses, since they are gone by the time it runs. (`this` is written out: C++20 deprecates
  capturing it through `[=]` alone.)
- Formatting is enforced by `.clang-format` (format-on-save in VS Code/CLion, or
  `clang-format -i src/**/*.cpp src/**/*.h tests/*.cpp`): one argument per line when a call
  doesn't fit, no one-line functions or `if`s, braces always.

## Dependencies

All fetched automatically by CMake (versions at the top of `CMakeLists.txt`, download logic in `cmake/`):

| Library | Used for |
|---|---|
| Slint 1.19 | UI (prebuilt on macOS arm64 / Linux; Windows: install Slint first) |
| Moonshine 0.1.6 | On-device streaming speech recognition (prebuilt; built from source on Windows ARM64) |
| ONNX Runtime 1.23.2 | Runs Moonshine's models (bundled with Moonshine; on Windows ARM64 Microsoft's build) |
| miniaudio | Audio capture, conversion to 16 kHz mono, ring buffer; WAV reading in tests |
| cpr (libcurl) | HTTP for Google Translate, model downloads and the dictionary |
| liboai (maintained fork) | OpenAI Responses API: sends the request JSON as is and parses the stream |
| nlohmann/json | JSON settings and HTTP bodies |
| magic_enum | Enum ↔ string |
| spdlog | Logging (set `SPDLOG_LEVEL=debug` for more detail, e.g. `SPDLOG_LEVEL=debug ./build/bin/listen-translate` on Linux) |
| utfcpp | Splitting UTF-8 text into characters |
| GoogleTest | Tests |

Besides the translation provider, the word lookup uses dictionaryapi.dev (entries) and Google
Translate's speech link (the spoken word, as MP3); both are free and need no key. The speech link
is not an official Google API and may stop working without notice; the speaker buttons then
stay hidden.

## Shipping

The build output folder (`build/x64/bin/` or `build/arm64/bin/` on Windows, `build/bin/` on
macOS and Linux)
contains everything needed next to the executable (the `data` folder is
created on first run; leave it out to ship without settings or models):

- **macOS:** `Listen Translate.app` (it holds the executable, `libslint_cpp.dylib` and the
  `data` folder; to ship without settings or models, delete `Contents/MacOS/data` first).
  Replacing the app also replaces its settings and models. To open on other Macs without a
  Gatekeeper warning it would have to be signed and notarized (not set up).
- **Windows:** `listen-translate.exe` + `slint_cpp.dll` + `onnxruntime.dll`
- **Linux:** `listen-translate` + `libslint_cpp.so` + `libmoonshine.so` + `libonnxruntime.so.1`
