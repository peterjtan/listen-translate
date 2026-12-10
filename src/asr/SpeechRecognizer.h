#pragma once

// Speech recognition ("ASR" = automatic speech recognition) behind a swappable interface.
//
// To add another engine (sherpa-onnx, a cloud streaming API, ...):
//   1. write a class that implements SpeechRecognizer, and
//   2. add a case to createSpeechRecognizer() in SpeechRecognizer.cpp.

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct AsrSettings;

// A piece of speech, roughly a sentence, as reported by the engine.
struct Segment {
    // Stays the same while the engine keeps refining this segment.
    uint64_t id = 0;
    std::string text;
    // True once the engine will never change this segment again.
    bool isFinal = false;
    // True if the engine cut continuous speech before this segment and heard the last moment of
    // the previous one again, so this one can start with words that were already recognized.
    bool overlapsPrevious = false;
};

class SpeechRecognizer {
  public:
    virtual ~SpeechRecognizer() = default;

    // Adds captured audio to the recognizer's buffer: 16 kHz mono, values between -1 and 1.
    virtual void addAudio(const std::vector<float>& samples) = 0;

    // Recognizes the buffered audio and returns the segments that changed since the last call.
    // Throws std::runtime_error on failure.
    virtual std::vector<Segment> poll() = 0;
};

// Receives human-readable progress, e.g. "Downloading speech model… 42%".
using ProgressCallback = std::function<void(const std::string& message)>;

// Creates the engine chosen in the settings, downloading its model first if needed.
// Throws std::runtime_error on failure. Returns nullptr if `cancelRequested` became true.
std::unique_ptr<SpeechRecognizer> createSpeechRecognizer(
    const AsrSettings& settings,
    const ProgressCallback& reportProgress,
    const std::atomic<bool>& cancelRequested
);
