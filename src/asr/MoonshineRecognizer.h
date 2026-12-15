#pragma once

// Moonshine streaming speech recognizer. Runs on-device (ONNX Runtime) through Moonshine's
// C++ API (moonshine-cpp.h).

#include "Settings.h"
#include "asr/SpeechRecognizer.h"

#include <cstddef>
#include <moonshine-cpp.h>
#include <string>

class MoonshineRecognizer : public SpeechRecognizer {
  public:
    // Loads the model. Throws moonshine::MoonshineException if it can't be loaded.
    MoonshineRecognizer(const std::string& modelDir, MoonshineModel model);

    // The stream keeps a pointer to the transcriber, so this object must not be copied or moved.
    MoonshineRecognizer(const MoonshineRecognizer&) = delete;
    MoonshineRecognizer& operator=(const MoonshineRecognizer&) = delete;

    void addAudio(const std::vector<float>& samples) override;

    std::vector<Segment> poll() override;

  private:
    // Declared in this order on purpose: members are destroyed in reverse order, so the stream
    // is closed before the transcriber it belongs to.
    moonshine::Transcriber m_transcriber;
    moonshine::Stream m_stream;
    // Counts of consecutive silent samples, reset when sound resumes.
    std::size_t m_silenceSent = 0;
    std::size_t m_silenceSkipped = 0;
    bool m_hasNewAudio = false;
};
