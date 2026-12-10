# listen-translate: notes for coding agents

Live captions with translation for any audio playing on the computer, in an always-on-top
"lyrics" window. C++20, Slint UI, Moonshine on-device speech recognition, translation through an
OpenAI-compatible API or Google.

**Read `README.md` first.** It has the code map, threads, conventions, tests and dependencies.
This file adds how to work here, and the decisions that are easy to undo by accident.

## Build and check

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release   # downloads dependencies on first run
cmake --build build
ctest --test-dir build --output-on-failure
clang-format -i <changed files>                           # style is enforced by .clang-format
```

- Dependencies come through CPM, cached in `cmake-cache/` (git-ignored). **All dependency
  versions are in the block at the top of `CMakeLists.txt`**; the download logic is in
  `cmake/*.cmake`.
- **Windows:** use Visual Studio's x64 compiler, with its bundled CMake and Ninja, and an
  installed Slint (`-DCMAKE_PREFIX_PATH=<Slint folder>`; see README). x64 only: Moonshine has no
  Windows ARM64 build (on ARM64 PCs the x64 app runs under emulation). Everything else needed
  (`/utf-8`, the GUI entry point, curl without libpsl) is set in the CMake files.
- CI (`.github/workflows/cmake.yml`) builds and runs the unit tests on macOS, Windows and Linux;
  the model test is skipped there. The app has been run by hand on macOS and Windows, not Linux.
- Run the build and the tests after every change, and say plainly what was and wasn't verified
  (for example "not tested against the real API", "not seen on screen").
- **Measuring:** `RUN_MODEL_TESTS=1` runs the end-to-end model test (caption latency and
  erasure). With `SPDLOG_LEVEL=debug` the log shows each translation's timing ("queued", "first
  text after") and the translation erasure.

## How the owner likes to work

- **Measure, don't assume.** Claims about latency, flicker, libraries or APIs get checked with a
  measurement or a trial build before they drive a decision, and the numbers go in the answer.
  When unsure whether a library or provider supports something, check its current docs or code;
  don't answer from memory.
- **Both latency and stability matter.** Captions should appear within about 200 ms; the
  translation should appear about when the transcription does. Neither may flicker: measure
  flicker as erasure (shown words later replaced, per final word; aim for under 0.2) for
  captions and translations alike.
- **Simple, readable code** over clever code: no dense one-liners, small named steps, comments
  that explain why. Prefer removing code to adding options. Comments stay general (no details
  of the machine it was developed on).
- **Don't add settings that weren't asked for.** Knobs for power users go on the settings
  window's **Expert** tab. Settings apply immediately (Enter, focus loss, or mouse-up on a
  slider); there are no Apply or Save buttons.
- **Errors for users are short and plain.** Details go to the log (`data/logs/`, started fresh
  on every launch). Throw `UserFacingError` with both parts; report with `reportError` /
  `reportWarning` (`src/Problems.h`).
- **Portable app:** everything it writes lives in `data/` next to the executable, never in
  system folders such as Application Support.
- **Spelling:** US or Canadian ("behavior", "initialize"), never UK.
- **Code organization:** one Slint component per `.slint` file; icons are SVG files in
  `ui/icons/`; UI code lives in `src/ui/` in namespace `ui` (`App` owns the logic, `ui::AppWindow`
  drives the windows). Lambdas capture `[&]`, not `[this]` (see README Conventions).
- When a decision belongs to the owner (a new dependency, a trade-off between latency, flicker
  and cost), lay out the options with numbers and a recommendation, then ask.

## Decisions to keep (and why)

Revisit these only with new measurements. Translation numbers below are from gpt-6-luna into
zh-CN, replaying 60 s of `tests/assets/two_cities.wav` in real time.

**Translation (`src/translate/`)**
- Uses the **OpenAI Responses API over HTTP** (`POST <base URL>/responses`): time to first text
  ~377 ms vs ~567 ms for Chat Completions. WebSocket mode was 35–120 ms faster, measured before
  HTTP kept its connection open (which saved ~65 ms of that). Not used: not all providers and
  models offer it, it doesn't reduce the number of requests (one `response.create` per
  update), can't cancel a response, and its cache only helps chained `previous_response_id`
  turns, which we don't use.
- HTTP goes through **liboai** (the maintained fork `jasonduncan/liboai`). It sends our JSON as
  is and uses our nlohmann/json and libcurl. Rejected: `olrea/openai-cpp` (can't stream,
  unmaintained); `ClickHouse/ai-sdk-cpp` (bundles its own json, needs OpenSSL, fixed `/v1/...`
  paths, no extra request fields).
- Each translation thread **keeps its HTTP connection open**: a `thread_local` liboai
  `netimpl::Session` with liboai's `SseParser`, because `Responses::create_stream` opens a new
  connection per request (about 65 ms more each, up to 150 ms). Google keeps a `cpr::Session` per
  thread for the same reason.
- liboai details: one API key for the whole process (set in the translator's constructor; safe
  because `App` stops the old pipeline before starting a new one); stream callbacks run inside
  libcurl, so no exception may escape them; `ApiRateLimited` (HTTP 429) is not an `ApiError` or
  `OpenAIException`, so it is caught separately.
- Every request sends the **whole current line** (including words still being recognized) plus
  the **translation currently shown**, with instructions to keep that wording where it still
  fits (without it every shown character was rewritten about twice per line), and to follow
  the caption when it **corrects words heard wrong** (without that, mistranslations of misheard
  words stayed to the end of the line). Current numbers (several runs): median 430–452 ms from
  caption change to translation on screen, erasure 1.0–1.7, 74 requests per minute.
- Rejected after measuring:
  - Sending only new words, or chaining with `previous_response_id`: slower, needs
    `store: true`, translated worse.
  - Translating clause by clause (split at punctuation, locked clauses frozen): p90 latency
    707 → 526 ms, but erasure 2.9, 98 requests per minute, and the model repeated earlier
    clauses.
  - Ending caption lines at locked sentence ends (shorter lines, shorter requests): the speech
    engine ends every unfinished guess with a period and the stabilizer keeps locked words'
    on-screen punctuation, so lines were cut mid-sentence ("It was the age." / "of wisdom,")
    and fragments were translated into garbage. Would need the engine's raw punctuation.
  - Sending a change that came within `partialDebounceMs` once the interval ends, instead of
    dropping it: at 500 ms no fewer requests; at 1000 ms 49/min, median 669 ms, p90 1199 ms,
    erasure 0.92, so no better than plain debounce below.
- **Debounce** (`partialDebounceMs`, "Translation interval" in the settings) is the measured
  way to send fewer requests: 0 ms → 74/min, median 430 ms, p90 866 ms, erasure 1.00;
  1000 ms → 45/min, median 514 ms, p90 1447 ms, erasure 0.62. Default is 0.
- Thread count, measured: 1 thread → median 583 ms, p90 957 ms (new text waits for the
  previous request); 2 → 462 / 619 ms; 3 → 460 / 616 ms. Three is kept as headroom for faster
  speech; idle threads cost nothing. An event loop (libcurl multi) was considered and rejected:
  liboai has no API for it, and it would add a lot of code for no measured gain.
- `TranslationWorker` runs up to 3 requests at once, skips requests that are outdated before
  they start, never shows an answer older than the one on screen, and only replaces a line's
  translation once the new one has caught up (no shrink-and-regrow).
- Known open problem: the model re-types a line's whole translation on every update, so delay
  grows with line length (a 94-character line took ~460 ms more after its first text).
- Users can add provider-specific request fields as JSON in the settings
  (`openAiResponsesFields`, default `{"reasoning": {"effort": "none"}, "store": false}`). They
  can't replace `model`, `instructions`, `input` or `stream`.

**Other**
- Slint uses the **prebuilt download** (macOS arm64, Linux) or an installed Slint (Windows); the
  configure stops otherwise. No build from source.
- **Fonts come from the OS**, never a hard-coded font name or language table. Slint falls back
  to system fonts per character but without the language, so on Windows some Chinese
  characters showed as empty boxes (with every Slint renderer). `src/ui/SystemFont.*` asks
  Windows (`LanguageFontGroup`) for its UI font for the spoken and the target language; macOS
  and Linux keep Slint's default. DirectWrite's `MapCharacters` works too but needs a COM class
  implementing `IDWriteTextAnalysisSource`.
- The caption stabilizer (`src/Stabilizer.*`) follows Google's research on stable live
  translation; see README and the end-to-end test's erasure numbers before changing it.

## Secrets and temporary files

- API keys live in `build/data/settings.json`. Never print, log, copy or commit them. A check
  against the real API can read the key from that file inside the program or script, but must
  not echo it.
- Experiments (temporary tests, fake servers, scripts, downloads, screenshots) go in a scratch
  folder or are clearly temporary. Remove all of them when done, including any CMake entries
  they needed, and say so.
