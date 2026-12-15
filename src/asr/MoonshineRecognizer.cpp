#include "asr/MoonshineRecognizer.h"

#include <algorithm>
#include <limits>
#include <magic_enum/magic_enum.hpp>
#include <spdlog/spdlog.h>

namespace {

// Stream::addAudio() runs its own transcription update whenever this much audio (in seconds)
// has arrived. Its result, including which lines changed or finished, would never reach us, so
// we turn that off and let poll() do all the updates.
const double s_noAutomaticUpdates = std::numeric_limits<double>::infinity();

// Limits how long speech without a pause can get before it is cut, even in the middle of a
// sentence; the next segment often repeats a word. Moonshine cuts earlier than this value says (20
// cut after 13.4 s, measured). Its default is 15. Longer means fewer cut
// sentences, but more audio to analyze on each update (measured on two videos, 6 minutes: 15 s
// cut 26 lines, 20 s cut 17; beyond that few are saved and updates get slower).
const char* const s_maxSegmentSeconds = "20";

// After such a cut, the next segment starts 0.48 s before the previous one ended. After a pause
// they overlap too, but by less than 0.3 s and without repeated words (measured).
constexpr float s_minCutOverlapSeconds = 0.4f;

} // namespace

MoonshineRecognizer::MoonshineRecognizer(const std::string& modelDir, MoonshineModel model) :
    m_transcriber(
        modelDir,
        static_cast<moonshine::ModelArch>(model),
        s_noAutomaticUpdates,
        "", // no spelling model
        {{"vad_max_segment_duration", s_maxSegmentSeconds}}
    ),
    m_stream(m_transcriber.createStream(s_noAutomaticUpdates)) {
    m_stream.start();
    spdlog::info("Moonshine {} loaded from {}", magic_enum::enum_name(model), modelDir);
}

void MoonshineRecognizer::addAudio(const std::vector<float>& samples) {
    constexpr int sampleRate = 16'000;
    if (samples.empty()) {
        return;
    }

    const bool silent = std::ranges::all_of(samples, [](float sample) {
        return sample == 0.0f;
    });
    if (silent) {
        // Give Moonshine two seconds of silence to finish the last caption.
        if (m_silenceSent >= 2 * sampleRate) {
            m_silenceSkipped += samples.size();
            return;
        }
        m_silenceSent += samples.size();
    } else {
        // When sound resumes, take the skipped sample count modulo the 512-sample VAD hop and feed
        // that remainder first to preserve VAD frame alignment.
        const auto padding = m_silenceSkipped % 512;
        if (padding != 0) {
            m_stream.addAudio(std::vector<float>(padding), sampleRate);
        }
        m_silenceSent = 0;
        m_silenceSkipped = 0;
    }

    m_stream.addAudio(samples, sampleRate);
    m_hasNewAudio = true;
}

std::vector<Segment> MoonshineRecognizer::poll() {
    if (!m_hasNewAudio) {
        return {};
    }
    // Moonshine re-analyzes once at least 200 ms of new audio has arrived; in between it returns
    // the previous transcript with no lines marked as changed. We don't force more frequent
    // analysis (FLAG_FORCE_UPDATE): guesses made from tiny slivers of new audio are noticeably
    // worse ("3-3", "Kim Kim") and make the captions flicker, while barely showing words sooner.
    moonshine::Transcript transcript;
    try {
        transcript = m_stream.updateTranscription();
    } catch (const moonshine::MoonshineException& error) {
        throw std::runtime_error(std::string("Moonshine transcription failed: ") + error.what());
    }
    m_hasNewAudio = false;

    std::vector<Segment> changedSegments;
    const moonshine::TranscriptLine* previousLine = nullptr;
    for (const moonshine::TranscriptLine& line : transcript.lines) {
        bool overlapsPrevious = false;
        if (previousLine != nullptr) {
            float previousEnd = previousLine->startTime + previousLine->duration;
            overlapsPrevious = previousEnd - line.startTime >= s_minCutOverlapSeconds;
        }
        previousLine = &line;

        bool hasChanged = line.isNew || line.isUpdated;
        if (!hasChanged) {
            continue;
        }
        changedSegments.push_back(
            Segment{
                .id = line.lineId,
                .text = line.text,
                .isFinal = line.isComplete,
                .overlapsPrevious = overlapsPrevious,
            }
        );
    }
    return changedSegments;
}
