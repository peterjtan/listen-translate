// End-to-end check with the real Moonshine model: streams a WAV file through the recognizer in
// 10 ms chunks (the way the audio thread delivers it) and polls every 100 ms of audio, then
// prints how much the captions flickered and how early words settled.
//
// Skipped by default because it downloads a model (~30 MB) on first run. Run it with:
//   RUN_MODEL_TESTS=1 ctest --test-dir build -R MoonshineEndToEnd --output-on-failure -V
//
// To measure with your own recording (any WAV; only the first TEST_SECONDS are used):
//   RUN_MODEL_TESTS=1 TEST_WAV=talk.wav TEST_SECONDS=120 ./build/bin/listen_translate_tests \
//       --gtest_filter='MoonshineEndToEnd*'

#include "Settings.h"
#include "Stabilizer.h"
#include "asr/SpeechRecognizer.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <gtest/gtest.h>
#include <iostream>
#include <map>
#include <miniaudio.h>
#include <optional>

namespace {

// Reads a WAV file as mono 16 kHz floats (miniaudio converts it for us).
std::vector<float> readWavAsMono16k(const std::string& path, int maxSeconds) {
    ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 1, 16000);
    ma_decoder decoder;
    if (ma_decoder_init_file(path.c_str(), &config, &decoder) != MA_SUCCESS) {
        throw std::runtime_error("Could not open " + path);
    }

    std::vector<float> samples(static_cast<size_t>(16000 * maxSeconds));
    ma_uint64 framesRead = 0;
    ma_decoder_read_pcm_frames(&decoder, samples.data(), samples.size(), &framesRead);
    ma_decoder_uninit(&decoder);

    samples.resize(framesRead);
    return samples;
}

std::string environmentOr(const char* name, const std::string& fallback) {
    const char* value = std::getenv(name);
    return value != nullptr ? value : fallback;
}

// Measures how long the stabilizer keeps words off the screen. For each word of a finished
// line: the time it was first shown (at its final position) minus the time the engine first
// recognized it there. Words that were only shown once the line finished count up to then.
// The engine's own delay comes on top, including the wait for its next analysis (it
// re-analyzes every 200 ms of new audio).
class DisplayDelayMeter {
  public:
    void recordEngineGuess(uint64_t segmentId, const std::string& text, double audioSeconds) {
        m_engineGuesses[segmentId].push_back(Snapshot{audioSeconds, wordsOf(text)});
    }

    void recordShownText(uint64_t segmentId, const std::string& text, double audioSeconds) {
        m_shownTexts[segmentId].push_back(Snapshot{audioSeconds, wordsOf(text)});
    }

    void recordFinalText(uint64_t segmentId, const std::string& text, double audioSeconds) {
        std::vector<std::string> finalWords = wordsOf(text);
        for (size_t index = 0; index < finalWords.size(); index++) {
            std::optional<double> recognizedAt =
                firstTimeShowing(m_engineGuesses[segmentId], index, finalWords[index]);
            if (!recognizedAt.has_value()) {
                continue; // only in the final text: the stabilizer had no chance to show it
            }
            double shownAt = firstTimeShowing(m_shownTexts[segmentId], index, finalWords[index])
                                 .value_or(audioSeconds);
            m_totalDelaySeconds += shownAt - *recognizedAt;
            m_wordCount++;
        }
        m_engineGuesses.erase(segmentId);
        m_shownTexts.erase(segmentId);
    }

    double averageDelayMilliseconds() const {
        if (m_wordCount == 0) {
            return 0.0;
        }
        return 1000.0 * m_totalDelaySeconds / static_cast<double>(m_wordCount);
    }

  private:
    struct Snapshot {
        double audioSeconds = 0;
        std::vector<std::string> words;
    };

    static std::optional<double> firstTimeShowing(
        const std::vector<Snapshot>& snapshots,
        size_t index,
        const std::string& word
    ) {
        for (const Snapshot& snapshot : snapshots) {
            if (index < snapshot.words.size() && isSameWord(snapshot.words[index], word)) {
                return snapshot.audioSeconds;
            }
        }
        return std::nullopt;
    }

    static std::vector<std::string> wordsOf(const std::string& text) {
        std::vector<std::string> words = splitIntoWords(text);
        std::erase_if(words, [](const std::string& word) {
            return word.find_first_not_of(" \t\n") == std::string::npos;
        });
        return words;
    }

    std::map<uint64_t, std::vector<Snapshot>> m_engineGuesses;
    std::map<uint64_t, std::vector<Snapshot>> m_shownTexts;
    double m_totalDelaySeconds = 0;
    size_t m_wordCount = 0;
};

} // namespace

TEST(MoonshineEndToEnd, StreamsAWavFileAndProducesFinishedLines) {
    if (std::getenv("RUN_MODEL_TESTS") == nullptr) {
        GTEST_SKIP() << "set RUN_MODEL_TESTS=1 to run (downloads a model)";
    }

    AsrSettings settings;
    std::atomic<bool> neverCancel = false;
    auto printProgress = [](const std::string& message) {
        std::cout << message << "\n";
    };
    std::unique_ptr<SpeechRecognizer> recognizer =
        createSpeechRecognizer(settings, printProgress, neverCancel);
    ASSERT_NE(recognizer, nullptr);

    std::string wavPath =
        environmentOr("TEST_WAV", std::string(TEST_ASSETS_DIR) + "/two_cities.wav");
    int maxSeconds = std::stoi(environmentOr("TEST_SECONDS", "30"));
    bool printCaptions = std::getenv("QUIET") == nullptr;
    std::vector<float> audio = readWavAsMono16k(wavPath, maxSeconds);

    const size_t samplesPerChunk = 160; // 10 ms at 16 kHz
    const size_t chunksPerPoll = 10;    // poll every 100 ms
    Stabilizer stabilizer(settings.stabilityPasses, settings.heldBackWords);
    ErasureCounter erasureCounter;
    DisplayDelayMeter delayMeter;
    std::vector<double> pollMilliseconds;
    std::vector<std::string> finishedLines;
    std::string finishedTextOfSegment; // the current segment's lines that are already finished

    size_t chunkCount = audio.size() / samplesPerChunk;
    for (size_t chunkIndex = 0; chunkIndex < chunkCount; chunkIndex++) {
        auto chunkStart = audio.begin() + static_cast<long>(chunkIndex * samplesPerChunk);
        std::vector<float> chunk(chunkStart, chunkStart + samplesPerChunk);
        recognizer->addAudio(chunk);

        bool isPollTime = (chunkIndex + 1) % chunksPerPoll == 0;
        if (!isPollTime) {
            continue;
        }

        auto pollStarted = std::chrono::steady_clock::now();
        std::vector<Segment> segments = recognizer->poll();
        std::chrono::duration<double, std::milli> pollDuration =
            std::chrono::steady_clock::now() - pollStarted;
        pollMilliseconds.push_back(pollDuration.count());

        double audioSeconds = static_cast<double>(chunkIndex + 1) / 100.0;
        for (const Segment& segment : segments) {
            if (segment.text.empty()) {
                continue;
            }
            if (!segment.isFinal) {
                delayMeter.recordEngineGuess(segment.id, segment.text, audioSeconds);
            }
            // Measured per segment, so moving words to a new line doesn't count as erasing them.
            std::string shownText = finishedTextOfSegment;
            for (const Caption& caption : stabilizer.update(segment)) {
                shownText = finishedTextOfSegment + caption.fullText();
                if (caption.isFinal) {
                    finishedTextOfSegment += caption.stable + " ";
                    finishedLines.push_back(caption.stable);
                }
                if (!printCaptions) {
                    continue;
                }
                if (caption.isFinal) {
                    std::cout << "[" << audioSeconds << "s] FINAL  " << caption.stable << "\n";
                } else {
                    // The tentative part is printed dimmed.
                    std::cout << "[" << audioSeconds << "s] " << caption.stable << "\033[2m"
                              << caption.tentative << "\033[0m\n";
                }
            }
            erasureCounter.recordShownText(segment.id, shownText, segment.isFinal);
            if (segment.isFinal) {
                delayMeter.recordFinalText(segment.id, shownText, audioSeconds);
                finishedTextOfSegment.clear();
            } else {
                delayMeter.recordShownText(segment.id, shownText, audioSeconds);
            }
        }
    }

    std::sort(pollMilliseconds.begin(), pollMilliseconds.end());
    double median = pollMilliseconds[pollMilliseconds.size() / 2];
    double p95 = pollMilliseconds[pollMilliseconds.size() * 95 / 100];
    double max = pollMilliseconds.back();
    std::cout << "\npoll latency: median=" << median << "ms p95=" << p95 << "ms max=" << max
              << "ms\n";
    std::cout << "erasure: " << erasureCounter.erasure() << " (" << erasureCounter.erasedWords()
              << " words erased, " << erasureCounter.finalWords() << " final words)\n";
    std::cout << "display delay: " << delayMeter.averageDelayMilliseconds()
              << "ms (average time a recognized word waited before being shown)\n";

    EXPECT_FALSE(finishedLines.empty());
}
