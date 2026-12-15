# How the caption stabilizer works

The speech engine doesn't hear a sentence once. It guesses the whole sentence again about every half
second, and each guess can change words it had before. The **stabilizer** (`src/Stabilizer.*`)
turns those changing guesses into captions people can read. It answers three questions:

1. Which words can be shown, and which of them are certain?
2. Where does a caption line end?
3. Which words did the engine hear twice?

```mermaid
flowchart LR
    audio["System audio"] --> engine["Speech engine<br/>(Moonshine)"]
    engine -- "guesses<br/>(Segment)" --> stabilizer["<b>Stabilizer</b>"]
    stabilizer -- "caption lines<br/>(Caption)" --> screen["Caption window"]
    stabilizer -- "caption lines<br/>(Caption)" --> translator["Translation"]
```

Words used below:

| Word | Meaning |
|---|---|
| **Segment** | A stretch of speech the engine recognizes as one piece. It ends at a pause, or is cut after about 13 seconds without one. It can hold several sentences. |
| **Guess** | The engine's current text for an unfinished segment. |
| **Final text** | The engine's last text for a segment. It never changes again. |
| **Line** | What the reader sees as one caption: usually one sentence. |
| **Erasure** | Our measure of flicker: words shown and later replaced, per word of final text. 0 means text only ever grew. |

## The life of a word

```mermaid
flowchart LR
    hidden["<b>Not shown</b>"] -- "not held back" --> tentative["<b>Tentative</b><br/>dimmed"]
    tentative -- "2 guesses<br/>in a row agree" --> locked["<b>Locked</b><br/>bright"]
    locked -- "the line ends" --> finished["<b>Finished</b><br/>never changes"]
```

- A **tentative** word is replaced as soon as a guess contradicts it.
- A **locked** word is replaced only if 2 guesses in a row agree on the correction.
- When the final text arrives, all its words are finished, whatever they were before.

"2 guesses" is the **Stability passes** setting; see [Settings](#settings).

## What happens to each guess

`Stabilizer::update()` runs these steps, in this order:

```mermaid
flowchart TD
    start(["New guess"]) --> repeated["Drop words the engine heard twice<br/><i>removeRepeatedStart</i>"]
    repeated --> done["Skip words already in finished lines<br/><i>removeFinishedLines</i>"]
    done --> isFinal{"Final text?"}
    isFinal -- yes --> finalLines["Split it into sentences<br/>and finish them all<br/><i>finalLines</i>"]
    isFinal -- no --> punctuation["Remove made-up punctuation<br/><i>withoutGuessedPunctuation</i>"]
    punctuation --> lock["Lock the words<br/>the last guesses agree on<br/><i>updateLockedWords</i>"]
    lock --> lineEnd{"Do the last guesses agree<br/>that a sentence ended?<br/><i>confirmedLineEnd</i>"}
    lineEnd -- yes --> finish["Finish this line and<br/>start the next one<br/><i>finishLine</i>"]
    lineEnd -- no --> choose
    finish --> choose["Choose the words to show<br/><i>chooseWordsToShow</i>"]
    choose --> show(["Changed lines go to the<br/>screen and the translation"])
    finalLines --> show
```

The sections below explain the ideas, starting with the most basic one. Their examples are real
output of the code, with the default settings. **Bold** words are locked, *italic* words are
tentative.

### 1. Locking: words become certain when guesses agree

This step is known as **local agreement**. The rule fits in one sentence:

> Find the longest prefix shared by the last two guesses. Update the locked words only
> when that prefix extends past the words the latest guess already matches.

For example, if “the cat sat” is locked and both guesses say only “the cat”, the line
keeps “sat”. If both guesses say “the cat ran”, they agree on a replacement and “ran” locks.

The engine changes its mind mostly about the newest words, because it has heard only part of them.
Words that come out the same in two guesses in a row are more likely to stay. So a word
is locked once two guesses in a row agree on it **and on every word before it**. A word that two
guesses agree on after a word they disagree on stays tentative.

| Guess from the engine | On screen |
|---|---|
| `We are gong.` | *We are gong* |
| `We are going to.` | **We are** *going to* |
| `We are going to the.` | **We are going to** *the* |
| `We are going to the park.` | **We are going to the** *park* |

Words are compared without capitals and punctuation, because the engine changes those often and
they matter little to the reader.

A single odd guess doesn't change locked words. A correction is accepted when guesses in a row
agree on it:

| Guess from the engine | On screen | Why |
|---|---|---|
| `the cat sat` | *the cat sat* | |
| `the cat sat on` | **the cat sat** *on* | |
| `the hat sat on` | **the cat sat** *on* | Only one guess says "hat": ignored. |
| `the hat sat on a` | **the hat sat on** *a* | Two in a row: corrected. |

How ours differs from the usual local agreement (as in
[SimulStreaming](https://github.com/ufal/SimulStreaming) and Whisper-Streaming):

| | Usual version | Ours | Why |
|---|---|---|---|
| Words not agreed on yet | Hidden | Shown dimmed | Captions should appear within about 200 ms. |
| Locked words | Never change | Change when 2 guesses in a row agree on a correction | Otherwise a misheard word would stay until the end of the line. |
| Comparing words | Exact text | Ignores capitals and punctuation | The engine changes those often, and they matter little. |
| After locking | Locked text is fed back to the engine | Not possible | Moonshine can't be told how a line starts. |

The translation uses a similar idea, see the end of [Background](#background).

### 2. Keeping what is on screen

The text on screen is left alone when a new guess only

- comes out shorter: nothing is erased;
- differs in capitals or punctuation: the words keep the form they were shown in.

The final text always wins, so any remaining difference is corrected once, at the end.

### 3. Removing made-up punctuation

About two in three unfinished guesses end with a period, wherever the speaker happens to be. The
engine also writes "..." where the speaker pauses. Left in, captions read "Okay, so. we're going",
and the translator treats it as two sentences. So the punctuation after the **last** word of a guess
is left out until another word follows.

### 4. Ending lines

A sentence normally gets its own line. The stabilizer recognizes a sentence boundary when

- the word ends with `.`, `?` or `!` (or `。`, `？`, `！`);
- it isn't an ellipsis or an abbreviation such as "Dr." or "U.S.";
- another word follows that doesn't start with a lowercase letter ("the age. of wisdom" goes on);
- the line has at least 3 words, so that "Okay." doesn't push an older line off the screen.

For longer sentences, a comma, semicolon or colon at the end of word 12 or later can also end a line.
If another word follows word 16, the line ends there at the latest. Spaces do not count.
The same rules apply to live guesses and final text. Moonshine can still end an audio segment
earlier, including in the middle of a sentence.

With the default settings, two consecutive guesses must agree on a live break:

```mermaid
flowchart LR
    found["A guess has<br/>a sentence end"] --> hold["Hold back the<br/>words after it"]
    hold --> agree{"Next guess<br/>agrees?"}
    agree -- yes --> finish["Finish the line.<br/>The words start<br/>the next line"]
    agree -- no --> goesOn["The line goes on<br/>with the words"]
```

| Guess from the engine | Line 1 | Line 2 |
|---|---|---|
| `This is not.` | *This is not* | |
| `This is not a drill.` | **This is not** *a drill* | |
| `This is not a drill. Do.` | **This is not a drill** | |
| `This is not a drill. Do not.` | **This is not a drill.** (finished) | *Do not* |
| Final: `This is not a drill. Do not ignore this.` | | **Do not ignore this.** (finished) |

In the third row, "Do" is **held back**. If it were shown on line 1, it would jump to line 2 half a
second later, and the translation of line 1 would contain it too. Splitting on the first guess
would avoid the wait, but of 78 sentence ends that appeared in a guess, 15 (1 in 5) were gone in the
next one. For example:

| Guess from the engine | On screen |
|---|---|
| `Complete rule one.` | *Complete rule one* |
| `Complete rule one. Test.` | **Complete rule one** |
| `Complete rule one, test everything.` | **Complete rule one, test** *everything* |

### 5. Dropping words heard twice

When someone talks without a pause, the engine cuts the segment, even in the middle of a sentence.
The next segment starts 0.48 seconds *before* that cut, so the last words can be recognized twice:

```text
Segment 1   ... a significant threat to encryption|
Segment 2                           |encryption  keeping sensitive ...
                                    |<- 0.48 s ->|
```

| Text from the engine | On screen |
|---|---|
| Segment 1, final: `A significant threat to encryption.` | **A significant threat to encryption.** (finished) |
| Segment 2: `Encryption.` | (nothing new) |
| Segment 2: `Encryption. Keeping.` | *Keeping* |
| Segment 2: `Encryption. Keeping sensitive.` | **Keeping** *sensitive* |

Words people really say twice must stay. `MoonshineRecognizer` tells the cases apart by the overlap:
all the cuts in our recordings overlap by 0.48 s, and segments that end at a pause by less than
0.3 s. It sets `Segment::overlapsPrevious` from 0.4 s up, and only then are repeated words dropped
(at most 3, plus a misheard half word before them).

## Settings

Both are on the **Expert** tab of the settings window.

| Setting | Default | Higher means |
|---|---|---|
| **Stability passes** (`stabilityPasses`) | 2 | More guesses must agree before words lock and lines end. Fewer corrections, but words stay dimmed longer and lines end later. |
| **Held-back words** (`heldBackWords`) | 0 | The last words of each guess, which are the least certain, wait before they appear. Less flicker, but every word appears later. |

## What it achieves

Measured by replaying the first 3 minutes of two YouTube videos with the Small model: a
[news explainer](https://www.youtube.com/watch?v=khu__Pmq-6U) ("News") and a fast
[travel video](https://www.youtube.com/watch?v=sIFphvUQvik) ("Travel"). "Before" is the stabilizer
with locking and keeping what is on screen only (steps 1 and 2). "Now" adds steps 3 to 5 and a
longer limit before the engine cuts a segment.

```mermaid
---
config:
  xyChart:
    height: 300
  themeVariables:
    xyChart:
      plotColorPalette: "#2a78d6"
---
xychart-beta
    title "Flicker: words replaced per final word (lower is better)"
    x-axis ["News, before", "News, now", "Travel, before", "Travel, now"]
    y-axis "Erasure" 0 --> 1.5
    bar [1.22, 1.04, 1.32, 0.85]
```

```mermaid
---
config:
  xyChart:
    height: 300
  themeVariables:
    xyChart:
      plotColorPalette: "#2a78d6"
---
xychart-beta
    title "Average length of a caption line (shorter is easier to read)"
    x-axis ["News, before", "News, now", "Travel, before", "Travel, now"]
    y-axis "Characters" 0 --> 140
    bar [120, 83, 115, 47]
```

| | News, before | News, now | Travel, before | Travel, now |
|---|---|---|---|---|
| Erasure | 1.22 | 1.04 | 1.32 | 0.85 |
| Average line length (characters) | 120 | 83 | 115 | 47 |
| Lines | 23 | 31 | 24 | 58 |
| Lines cut in the middle of a sentence | 10 | 6 | 9 | 10 |
| Lines that repeat the word before them | 7 | 0 | 1 | 1 |
| Average time a recognized word waits before it is shown | 56 ms | 61 ms | 81 ms | 109 ms |

The last row is the price: holding back words after a sentence end delays them by one guess.

## Known limits

- **Flicker is still above the goal** of 0.2 erased words per final word. Tentative words are shown
  right away, so they change when the engine changes its mind. **Held-back words** reduces this, at
  the cost of a delay.
- **Line width varies.** The 16-word limit controls caption length. Long words and larger
  fonts can still make a caption wrap across several rows.
- **Misheard words** can't be fixed here. The stabilizer only chooses between the engine's guesses.
- **Short sentences in Chinese and Japanese:** the minimum of 3 words per line counts characters in
  these languages, so very short lines are possible. This hasn't been tested with real speech.

## Changing it

1. Add the guesses that go wrong as a test in `tests/StabilizerTest.cpp`. It has tests
   for each idea above.
2. Measure before and after on the same recording. The test prints **erasure** and **display
   delay** (see [Tests](../README.md#tests) in the README):

   ```sh
   RUN_MODEL_TESTS=1 TEST_WAV=talk.wav TEST_SECONDS=180 QUIET=1 \
       ./build/bin/listen_translate_tests --gtest_filter='MoonshineEndToEnd*'
   ```

   It uses the Tiny model, so its numbers differ from those above.
3. Check the decisions in [AGENTS.md](../AGENTS.md), which lists what was tried and why.

## Background

Locking is known as *local agreement*. It was introduced by Danni Liu, Gerasimos Spanakis and Jan
Niehues in
[Low-Latency Sequence-to-Sequence Speech Recognition and Translation by Partial Hypothesis Selection](https://arxiv.org/abs/2005.11185)
(Interspeech 2020), which compares the outputs of two consecutive audio chunks and keeps the start
they agree on. Holding back the last words (*mask-k*) and keeping what is on
screen (*biasing*) come from Google's work on live translation:
[Stabilizing Live Speech Translation in Google Translate](https://research.google/blog/stabilizing-live-speech-translation-in-google-translate/)
and "Re-translation versus Streaming for Simultaneous Translation" (Arivazhagan et al., 2020).

For unfinished captions, `TranslationWorker` sends only locked words. The OpenAI-compatible
prompt asks the model to keep the wording on screen where it still fits. If the caption shrinks,
the worker omits the previous translation because it may include words from the next line.
The model can revise any part of the translation. A new stream replaces the text on screen
once it catches up in length or finishes, even if the completed answer is shorter.
