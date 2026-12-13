# listen-translate

[![CMake CI](https://github.com/peterjtan/listen-translate/actions/workflows/cmake.yml/badge.svg)](https://github.com/peterjtan/listen-translate/actions/workflows/cmake.yml)

Live captions and translation for whatever your computer is playing, shown in an always-on-top,
semi-transparent "lyrics" window. C++20, with a Slint UI and on-device speech recognition
(Moonshine).

Platforms: macOS 14.2+ and Windows (x64 and ARM64; tested). Linux builds and passes the unit
tests in CI, but the app itself hasn't been run there yet.

## Build & run

You need CMake (3.24+), Ninja and a C++20 compiler. On macOS: `brew install cmake ninja`.

On Windows: Visual Studio's "Desktop development with C++" includes CMake and Ninja; run the
commands below from the "Native Tools" prompt for your processor ("x64" or "ARM64"). Install
Slint first with the matching `Slint-cpp-<version>-win64-MSVC-AMD64.exe` or `-ARM64.exe`
installer from [Slint's releases](https://github.com/slint-ui/slint/releases) (version in
`CMakeLists.txt`), and add `-DCMAKE_PREFIX_PATH=<Slint folder>` to step 1. On ARM64, the first
configure also builds Moonshine from source (about 2 minutes, including a 177 MB download),
since Moonshine publishes no Windows ARM64 build. The native ARM64 app recognizes speech about
twice as fast as the x64 app under emulation.

```sh
# 1. Configure: read CMakeLists.txt, download dependencies, generate the build files.
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release

# 2. Build: compile and link (only what changed since last time).
cmake --build build

# 3. Run.
open build/listen-translate.app        # macOS (or double-click it in Finder)
./build/listen-translate               # Windows and Linux
```

On macOS the build makes an app bundle, `listen-translate.app`, so the app starts without a
Terminal window and macOS asks for the system-audio permission for listen-translate itself.
(Started from Terminal instead, as `./build/listen-translate.app/Contents/MacOS/listen-translate`,
the permission goes to Terminal.)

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
(`build/data/` when run from the build folder; on macOS inside the app bundle,
`listen-translate.app/Contents/MacOS/data/`), never into your user profile:

| Path | Contents |
|---|---|
| `data/settings.json` | Settings |
| `data/models/<language>-<model>/` | Downloaded speech models |
| `data/logs/listen-translate.log` | Log of the current run (started fresh on every launch); look here for the details behind an on-screen error |

Move or copy the executable's folder and the settings and models come along. The folder must be
writable.

### Cleaning

| Command | Removes |
|---|---|
| `rm -rf build` | Everything in the build folder, including the data folder (settings, downloaded models); run step 1 again afterwards. |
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
languages), with Google Translate's voice. The captions keep running while it plays: on macOS
and Windows the capture leaves out the app's own sound (on Linux, and on Windows with a
specific audio source chosen, the word may show up as a caption). Close the card with × or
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
(`POST <base URL>/responses`). Translated text appears as it arrives. Each request includes the
translation already on screen and asks the model to keep its wording, and the app keeps the start
of a line as first shown, so a line grows instead of being rephrased on every update. With
`SPDLOG_LEVEL=debug` the log reports how much shown translation text was still replaced
("Translation flicker"). It works with OpenAI and
any provider offering the Responses API. Enter the provider's API base URL in **Base URL**, for
example `https://api.openai.com/v1` for OpenAI, and leave **API key** empty for a server that
needs none.

**Request fields (JSON)** are added to every request, as the provider documents them, for
example `{"temperature": 0.2}`. They can't replace `model`, `instructions`, `input` or `stream`.
The default, `{"reasoning": {"effort": "none"}, "store": false}`, turns off the model's
thinking, which would delay captions; remove `reasoning` for a model that doesn't accept it.

Problems (a missing audio device, a failed translation, an unreadable settings file, ...) appear
as a short message at the top of the caption window for 5 seconds: errors in red, warnings in
amber; click to dismiss early. The technical details are in the log file (see below).

## Tests

```sh
ctest --test-dir build --output-on-failure        # unit tests
RUN_MODEL_TESTS=1 ./build/listen_translate_tests --gtest_filter='MoonshineEndToEnd*'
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
| `src/audio/SystemAudioCapture.*` | System-audio capture with miniaudio, delivered as 16 kHz mono |
| `src/audio/MacSystemAudioTap.*` | macOS only: exposes system audio as an input device miniaudio can record |
| `src/asr/` | Speech recognition interface, Moonshine implementation, model download |
| `src/ui/` | C++ side of the UI, namespace `ui` (like the classes generated from the `.slint` files): `AppWindow` (drives the windows; tells `App` about user actions through handlers it registers), `CaptionBoard` (the caption lines on screen), `CaptionWords` (splits a line into clickable words), `SettingsForm` (settings ↔ settings window, font and color presets) |
| `src/translate/` | Translation interface, Google and OpenAI Compatible (Responses API, through liboai) backends, worker thread |
| `src/dictionary/` | Word lookup: `WordLookup` (background thread: entry, translation, recordings), `DictionaryServices` (dictionaryapi.dev entries and Google Translate's speech), `DictionaryEntry` (what the card shows) |
| `src/audio/SoundPlayer.*` | Plays a spoken word (MP3) with miniaudio |
| `ui/listen_translate_ui.slint` | UI entry point: re-exports the windows and structs C++ uses; compiled (with everything it imports) to `listen_translate_ui.h` at build time |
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
  (miniaudio's `ma_pcm_rb`): no locks, no memory allocation.
- **Pipeline thread** (`Pipeline`): every 100 ms takes the new audio from the ring buffer, gives
  it to the recognizer and reports captions.
- **Translation threads** (`TranslationWorker`): do the HTTP calls, up to 3 at once so new text never waits for an older request. With `SPDLOG_LEVEL=debug`, the log shows how long each translation took and how much of that was the model.

- **Word lookups** (`WordLookup`): each clicked word is looked up with `std::async` (dictionary
  entry, translation, spoken word), so a click never waits; a lookup stops early once a newer
  word is clicked.

Results reach the UI through `PipelineListener`; `App` hands them to the UI thread with
`slint::invoke_from_event_loop` and passes them on to `ui::AppWindow`.

### Audio

miniaudio records system audio and converts it to 16 kHz mono float, the speech model's native
format, so no other part of the app deals with sample rates or channels:

- **Windows:** miniaudio's loopback mode on the output device.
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
| spdlog | Logging (set `SPDLOG_LEVEL=debug` for more detail, e.g. `SPDLOG_LEVEL=debug ./build/listen-translate`) |
| utfcpp | Splitting UTF-8 text into characters |
| GoogleTest | Tests |

Besides the translation provider, the word lookup uses dictionaryapi.dev (entries) and Google
Translate's speech link (the spoken word, as MP3); both are free and need no key. The speech link
is not an official Google API and may stop working without notice; the speaker buttons then
stay hidden.

## Shipping

The `build/` folder contains everything needed next to the executable (the `data` folder is
created on first run; leave it out to ship without settings or models):

- **macOS:** `listen-translate.app` (it holds the executable, `libslint_cpp.dylib` and the
  `data` folder; to ship without settings or models, delete `Contents/MacOS/data` first).
  Replacing the app also replaces its settings and models. To open on other Macs without a
  Gatekeeper warning it would have to be signed and notarized (not set up).
- **Windows:** `listen-translate.exe` + `slint_cpp.dll` + `onnxruntime.dll`
- **Linux:** `listen-translate` + `libslint_cpp.so` + `libmoonshine.so` + `libonnxruntime.so.1`
