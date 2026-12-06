#include "asr/MoonshineRecognizer.h"

#include <limits>
#include <magic_enum/magic_enum.hpp>
#include <spdlog/spdlog.h>

namespace {

// Stream::addAudio() runs its own transcription update whenever this much audio (in seconds)
// has arrived. Its result, including which lines changed or finished, would never reach us, so
// we turn that off and let poll() do all the updates.
const double s_noAutomaticUpdates = std::numeric_limits<double>::infinity();

} // namespace

MoonshineRecognizer::MoonshineRecognizer(const std::string& modelDir, MoonshineModel model) :
    m_transcriber(modelDir, static_cast<moonshine::ModelArch>(model)),
    m_stream(m_transcriber.createStream(s_noAutomaticUpdates)) {
    m_stream.start();
    spdlog::info("Moonshine {} loaded from {}", magic_enum::enum_name(model), modelDir);
}

void MoonshineRecognizer::addAudio(const std::vector<float>& samples) {
    // 16 kHz is Moonshine's native rate, so it doesn't need to resample.
    m_stream.addAudio(samples, 16000);
}

std::vector<Segment> MoonshineRecognizer::poll() {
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

    std::vector<Segment> changedSegments;
    for (const moonshine::TranscriptLine& line : transcript.lines) {
        bool hasChanged = line.isNew || line.isUpdated;
        if (!hasChanged) {
            continue;
        }
        changedSegments.push_back(
            Segment{
                .id = line.lineId,
                .text = line.text,
                .isFinal = line.isComplete,
            }
        );
    }
    return changedSegments;
}
