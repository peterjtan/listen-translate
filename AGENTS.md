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

- Dependencies come through CPM, cached in `cmake-cache/` (git-ignored). CPM itself is downloaded
  at configure time, pinned by hash. **All dependency versions are in the block at the top of
  `CMakeLists.txt`**; the download logic is in `cmake/*.cmake`.
- CI (`.github/workflows/cmake.yml`) builds and runs the unit tests on macOS, Windows and Linux.
  The model test is skipped there. Only macOS has been run by hand; the app has never been run on
  Windows or Linux.
- Run the build and the tests after every change, and say plainly what was and wasn't verified
  (for example "not tested against the real API", "not seen on screen").

## How the owner likes to work

- **Measure, don't assume.** Claims about latency, flicker, libraries or APIs get checked with a
  measurement or a trial build before they drive a decision, and the numbers go in the answer.
  When unsure whether a library or provider supports something, check its current docs or code;
  don't answer from memory.
- **Both latency and stability matter.** Captions should appear within about 200 ms; the
  translation should appear about when the transcription does. Neither may flicker: measure
  flicker as erasure (shown words later replaced, per final word; aim for under 0.2) for
  captions and translations alike.
- **Simple, readable code** over clever code. Prefer removing code to adding options.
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

Revisit these only with new measurements.

**Translation (`src/translate/`)**
- Uses the **OpenAI Responses API over HTTP** (`POST <base URL>/responses`). It was switched to
  Chat Completions once (in a Codex session), then back. Measured with gpt-6-luna, time to first
  text was ~377 ms for Responses vs ~567 ms for Chat Completions. WebSocket mode was measured too:
  35–120 ms faster again, but rejected to keep providers compatible.
- HTTP goes through **liboai** (the maintained fork `jasonduncan/liboai`, pinned in the versions
  block). It sends our JSON as is and uses our nlohmann/json and the system libcurl. Rejected:
  `olrea/openai-cpp` (can't stream, unmaintained); `ClickHouse/ai-sdk-cpp` (bundles its own json,
  needs OpenSSL, fixed `/v1/...` paths, no extra request fields).
- liboai keeps **one API key for the whole process**. It is set once in the translator's
  constructor; that is safe because `App` stops the old pipeline before starting a new one.
  liboai's stream callbacks run inside libcurl: never let an exception escape them.
- Every request sends the **whole current line** (including words still being recognized) plus
  the **translation currently shown**, with instructions to keep that wording where it still
  fits. That cut translation erasure from ~2 to ~0 at no latency cost. Don't send only new words
  or chain with `previous_response_id`: measured slower, it needs `store: true`, and it translated
  worse.
- `TranslationWorker` runs up to 3 requests at once, skips requests that are outdated before
  they start, never shows an answer older than the one on screen, and only replaces a line's
  translation once the new one has caught up (no shrink-and-regrow). The translation no longer
  holds back its last words.
- Users can add provider-specific request fields as JSON in the settings
  (`openAiResponsesFields`, default `{"reasoning": {"effort": "none"}, "store": false}`). They
  can't replace `model`, `instructions`, `input` or `stream`.

**Other**
- Slint uses the **prebuilt download** (macOS arm64, Linux) or an installed Slint (Windows); the
  configure stops otherwise. No build from source.
- The caption stabilizer (`src/Stabilizer.*`) follows Google's research on stable live
  translation; see README and the end-to-end test's erasure numbers before changing it.

## Secrets and test data

- API keys live in `build/data/settings.json`. Never print, log, copy or commit them. A check
  against the real API can read the key from that file inside the program or script, but must
  not echo it.
- For one-off checks against the real API or a fake server, a temporary test or a script in a
  scratch folder is fine. Remove it afterwards and say so.
