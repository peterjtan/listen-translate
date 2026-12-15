# listen-translate: notes for coding agents

Live captions with translation for any audio playing on the computer, in an always-on-top
"lyrics" window. C++20, Slint UI, Moonshine on-device speech recognition, translation through an
OpenAI-compatible API or Google.

**Read `README.md` first.** It has the code map, threads, conventions, tests and dependencies.
`docs/stabilizer.md` explains the caption stabilizer; keep it up to date when you change it.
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
- **Windows:** use Visual Studio's compiler for the target (x64 or ARM64), with its bundled
  CMake and Ninja, and an installed Slint for the same processor
  (`-DCMAKE_PREFIX_PATH=<Slint folder>`; see README). Everything else needed
  (`/utf-8`, the GUI entry point, curl without libpsl) is set in the CMake files.
- CI (`.github/workflows/cmake.yml`) builds and runs the unit tests on macOS, Windows (x64 and
  ARM64) and Linux; the model test is skipped there. The app has been run by hand on macOS and
  Windows, not Linux.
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
  drives the windows). Lambdas capture `[&]`, or `[=, this]` when they run later (see README
  Conventions).
- When a decision belongs to the owner (a new dependency, a trade-off between latency, flicker
  and cost), lay out the options with numbers and a recommendation, then ask.

## Decisions to keep (and why)

Revisit these only with new measurements. Translation numbers below are from gpt-6-luna into
zh-CN, replaying 60 s of `tests/assets/two_cities.wav` in real time.

**Web requests**
- Each service calls cpr (or liboai) directly; there is no shared HTTP wrapper. One was tried
  and removed: 199 lines to save ~40 across five call sites.
- Considered and rejected for now: moving web calls to Python (embedded or as a helper
  process). It would add a runtime per OS for ~300 lines of HTTP code.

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
- OpenAI requests have a 15 s deadline from connection setup through the end of the stream.
  A 5 s deadline cut off streams that took 7.5–10.4 s to complete in a live probe. Pausing and
  quitting wait for in-flight requests.
- liboai keeps **one API key for the whole process**, and refuses a per-request
  `Authorization` header. `App` sets it (`setOpenAiApiKey`) on the UI thread while no request
  is running: in its constructor, and in `applySettings` after stopping the old pipeline and
  word lookup, before starting new ones. (It used to be set in the translator's constructor,
  which runs on the pipeline thread and would race with the word lookup's own translator.)
  Other liboai details: stream callbacks run inside libcurl, so no exception may escape them;
  `ApiRateLimited` (HTTP 429) is not an `ApiError` or `OpenAIException`, so it is caught
  separately.
- A line still being spoken is sent **without its dimmed words** (only the locked ones; finished
  lines are sent whole). Measured on a real-time replay of `two_cities.wav` (Small model):
  requests 78 → 60, translations shown from words heard wrong 43–49% → 0%, erasure 0.62–0.83 →
  0.35–0.66; but the median wait until a word's correct translation shows 400–530 → 870–920 ms
  (p90 about the same, 0.9–1.4 s). Debounce 1000 ms saved more requests (46–48) with a lower
  median (770–820 ms) but a worse p90 (1.5 s), and still translated misheard words (35–37%).
- Send the **current line** with the **source and translation currently shown**, with
  instructions to keep that wording where it still fits (without it every shown character was
  rewritten about twice per line), and to follow the caption when it **corrects words heard
  wrong** (without that, mistranslations of misheard words stayed to the end of the line). It
  also forbids ellipses: the model marked unfinished captions with "……" and then kept it as part
  of the shown translation.
- OpenAI-compatible caption requests also send up to five earlier finalized source captions
  for terminology and references. Keep tentative words and the current line out of this history.
- **Allow the model to revise the opening** (owner decision). Keep wording guidance in the
  prompt. An earlier version rejected one answer that changed the opening. Before switching
  to locked words only, that reduced opening rewrites from 34–60 to 12–31 per video on two
  three-minute replays, but could hide a valid translation.
- Rejected after measuring:
  - Sending only new words, or chaining with `previous_response_id`: slower, needs
    `store: true`, translated worse.
  - Translating clause by clause (split at punctuation, locked clauses frozen): p90 latency
    707 → 526 ms, but erasure 2.9, 98 requests per minute, and the model repeated earlier
    clauses.
  - Letting the model return only the text after a fixed start: it lost track of where to go on,
    so lines were garbled ("然后我脆弱。") and erasure rose to 3–5.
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
  they start, and drops results older than the one on screen. OpenAI Compatible streams plain
  text for the first answer. An extension separated by sentence punctuation can stream an
  append to a completed translation. The prompt asks for an edit marker (`=` for a complete
  translation, or `+` for a suffix where allowed). If an append was allowed and the edit is
  invalid, retry once for a complete translation within the original deadline. Replacements for
  existing text appear after the answer finishes. Ignore streamed commentary items.
- Users can add provider-specific request fields as JSON in the settings
  (`openAiResponsesFields`, default
  `{"reasoning": {"effort": "none"}, "store": false, "temperature": 0}`). They
  can't replace `model`, `instructions`, `input`, `stream` or `text.format`.

**Word lookup (`src/dictionary/`)**
- Clicking a caption word shows an entry from the **Free Dictionary API** (dictionaryapi.dev,
  English, Wiktionary data) plus the word translated by the **selected translation provider**,
  so it works with Google as well as OpenAI Compatible. Measured on 16 words: all found,
  22–74 ms; 11 with IPA, labeled US/UK only where Wiktionary has a recording.
  Rejected: asking the OpenAI-compatible model for the whole entry (tried first; it needs that
  provider, so it didn't work for Google Translate users); Google's Cloud Translation API (no
  dictionary data; translate.google.com's dictionary is an undocumented endpoint).
- JSON answers are read by mapping them onto structs (`NLOHMANN_DEFINE_TYPE_..._WITH_DEFAULT`,
  as in Settings.h), not by walking the JSON by hand.
- Pronunciation audio: **Google Translate's speech link** (`translate.google.com/translate_tts`
  with `client=tw-ob`, `tl=` en-US, en-GB or the spoken language, `q=` the word), MP3. **Not an
  official API**: the internal link translate.google.com uses. Google publishes no terms or limits
  for it and can block or change it without notice; the owner accepted that risk on 2026-12-12 for
  full coverage and less code. Measured: all 7 test words in both accents, 65–208 ms; US and UK
  give different files. Findings on its parameters: without `client` Google redirects to its
  "unusual traffic" CAPTCHA page (`google.com/sorry`); any `client` value works (`tw-ob`, `gtx`,
  `t`, `webapp`); no `tk` token is needed; text is limited to 200 characters (201 → HTTP 400).
  Anything but HTTP 200 means no audio (logged). The official alternative is Google Cloud
  Text-to-Speech (needs a key with billing). Replaced: Wiktionary recordings from Wikimedia
  Commons (real voices, but only US 9 / UK 5 of 16 words, and two requests). Also rejected:
  dictionaryapi.dev's recording links (403/404); opendictionaryapi.com (same data and format as
  dictionaryapi.dev, unknown operator, returned HTTP 500 DATABASE_ERROR for every word on
  2026-12-12); sherpa-onnx Kokoro TTS (all words, but ~155 MB of models, 0.4–0.9 s per word on an
  M4, and an ONNX Runtime version clash with Moonshine: 1.28 vs 1.23).
- The spoken word plays **without pausing capture**: the capture leaves out the app's own process
  (macOS: our Core Audio process object in the tap's exclude list, available from the first Core
  Audio call; Windows: miniaudio's `wasapi.loopbackProcessExclude`, Windows 10 2004+, only for the
  default device). Linux has no per-app exclusion, so there (and on Windows with a specific
  device) the word may be captioned; the owner accepted that over keeping the pause code.
- Caption words are laid out one by one in a Slint `FlexboxLayout` (Slint 1.19, not
  experimental), each clickable; dragging a word still moves the window.

**Other**
- **Pause stops the pipeline**; resume starts a new one (reloads the model: ~2.1 s with Small on
  an M4, measured from the log). Chosen by the owner over keeping it running with audio thrown
  away: less code, and one way to drop stale results (`App::showFromPipeline`'s pipeline id,
  bumped by `stopPipeline`). Slint has no way to remove queued `invoke_from_event_loop` tasks.
- macOS builds an **app bundle** (`Listen Translate.app`, `cmake/Info.plist`): a bare
  executable opens a Terminal window, and macOS would give the system-audio permission to
  Terminal. `NSAudioCaptureUsageDescription` must stay in the Info.plist, or macOS silently
  denies the audio tap. The data folder stays next to the executable, inside the bundle
  (`Contents/MacOS/data`), by the owner's choice; replacing the app replaces its settings and
  models. The app finds itself through the OS (`CFBundleCopyExecutableURL` on macOS,
  `GetModuleFileNameW` on Windows, `/proc/self/exe` on Linux).
- Slint uses the **prebuilt download** (macOS arm64, Linux) or an installed Slint (Windows); the
  configure stops otherwise. No build from source.
- **Moonshine on Windows ARM64 is built from source** (`cmake/MoonshineWindowsArm64.cmake`),
  since Moonshine publishes no Windows ARM64 build, with Microsoft's ARM64 build of the ONNX
  Runtime version Moonshine bundles elsewhere. Worth it: Moonshine's benchmark on `two_cities.wav`,
  average update 37 → 20 ms (Tiny) and 122 → 57 ms (Small) compared with the x64 build under
  emulation; end-to-end p95 51 → 31 ms (Tiny), same captions. Its first configure takes about
  2 minutes (177 MB source download, then a build). If Moonshine starts publishing a Windows
  ARM64 build, use that instead.
- **Fonts come from the OS**, never a hard-coded font name or language table. Slint falls back
  to system fonts per character but without the language, so on Windows some Chinese
  characters showed as empty boxes (with every Slint renderer). `src/ui/SystemFont.*` asks
  Windows (`LanguageFontGroup`) for its UI font for the spoken and the target language; macOS
  and Linux keep Slint's default. DirectWrite's `MapCharacters` works too but needs a COM class
  implementing `IDWriteTextAnalysisSource`.
- **Prefer sentence breaks.** From word 12, allow a comma, semicolon or colon to end a line.
  Split at word 16 if more words follow. Keep Moonshine's 20-second segmentation setting.
  For sentence boundaries, the stabilizer ends a line when the last guesses agree,
  in the engine's raw punctuation, that a sentence ended and another one follows. It never uses
  the punctuation at the end of a guess (about 2 in 3 unfinished guesses end with a made-up
  period) and doesn't show it either, since the translator took it for a sentence end. An
  earlier version used the on-screen punctuation and cut lines mid-sentence. On the two videos,
  together with the next two points: average line 120/115 → 83/47 characters, caption erasure
  1.22/1.32 → 1.04/0.85.
- **Words after a sentence end are held back until the next guess confirms it**, so they never
  jump from one line to the next (and never get into the old line's translation). Splitting on
  the first guess would be faster, but 1 in 5 of those sentence ends is gone in the next guess.
  Cost: a word waits 20–60 ms longer on average.
- Moonshine cuts speech without a pause, even mid-sentence, often repeating a word.
  `vad_max_segment_duration` sets when, but not in exact seconds: 20 cut after 13.4 s. 20 instead of
  its default 15: cut lines 26 → 17 on the two videos (19 before sentences had their own lines),
  caption erasure +0.03–0.17, p95 update time +40–50 ms. 30 and 45 save few more and are slower.
  Some lines are still cut there. After such a cut the segments overlap by 0.48 s (after
  a pause by less than 0.3 s), which is how the stabilizer knows it may drop repeated words.
- **Moonshine's word timestamps are not used** to decide which words to hold back (the idea of
  AlignAtt, from SimulStreaming). Moonshine 0.1.6 gets them wrong while speculative decoding is
  on (moonshine-ai/moonshine#247: 55–62% of words had zero or negative length) and always reports
  confidence 1.0 (#230). With speculative decoding off they are right, but p95 update time rose
  54 → 100 ms (Tiny) and 140 → 241 ms (Small), plus a 32/81 MB download. And they predict
  changes no better than a word's position: holding back words that end within 0.1 s of the
  audio end held back 111 words to catch 26 later changes (Small), "the last word" 67 to catch
  27. Measured on `two_cities.wav`. Revisit only once #247 is fixed.
- **Skip digital silence** after feeding two seconds of zeros so Moonshine can finish the
  last line. Skip only all-zero buffers. When sound resumes, take the skipped sample count
  modulo the 512-sample VAD hop and feed that remainder first to preserve VAD frame
  alignment. Capture and its polling interval stay active.
- The caption stabilizer (`src/Stabilizer.*`) follows Google's research on stable live
  translation; see `docs/stabilizer.md` and the end-to-end test's erasure numbers before
  changing it.

## Secrets and temporary files

- API keys live in `settings.json` in the data folder (`build/data/` on Windows and Linux,
  `build/bin/Listen Translate.app/Contents/MacOS/data/` on macOS). Never print, log, copy or commit
  them. A check against the real API can read the key from that file inside the program or
  script, but must not echo it.
- Experiments (temporary tests, fake servers, scripts, downloads, screenshots) go in a scratch
  folder or are clearly temporary. Remove all of them when done, including any CMake entries
  they needed, and say so.
