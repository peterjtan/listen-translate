#include "audio/SoundPlayer.h"

#include "Problems.h"

namespace {

// Runs on miniaudio's playback thread: fills the device buffer from the decoder, silence after
// the end.
void fillBuffer(ma_device* device, void* output, const void* /*input*/, ma_uint32 frameCount) {
    auto* decoder = static_cast<ma_decoder*>(device->pUserData);
    ma_decoder_read_pcm_frames(decoder, output, frameCount, nullptr);
}

void throwIfFailed(ma_result result, const char* what) {
    if (result != MA_SUCCESS) {
        throw UserFacingError(
            "Couldn't play the pronunciation.",
            std::string(what) + ": " + ma_result_description(result)
        );
    }
}

} // namespace

SoundPlayer::Playback::~Playback() {
    if (deviceReady) {
        ma_device_uninit(&device); // stops the device and waits for its thread
    }
    if (decoderReady) {
        ma_decoder_uninit(&decoder);
    }
}

void SoundPlayer::play(std::vector<uint8_t> file) {
    stop();

    auto playback = std::make_unique<Playback>();
    playback->file = std::move(file);

    // Decode to 32-bit float; the device uses the file's channels and sample rate.
    ma_decoder_config decoderConfig = ma_decoder_config_init(ma_format_f32, 0, 0);
    throwIfFailed(
        ma_decoder_init_memory(
            playback->file.data(),
            playback->file.size(),
            &decoderConfig,
            &playback->decoder
        ),
        "Decoding the recording"
    );
    playback->decoderReady = true;

    ma_device_config deviceConfig = ma_device_config_init(ma_device_type_playback);
    deviceConfig.playback.format = playback->decoder.outputFormat;
    deviceConfig.playback.channels = playback->decoder.outputChannels;
    deviceConfig.sampleRate = playback->decoder.outputSampleRate;
    deviceConfig.dataCallback = fillBuffer;
    deviceConfig.pUserData = &playback->decoder;
    throwIfFailed(
        ma_device_init(nullptr, &deviceConfig, &playback->device),
        "Opening the playback device"
    );
    playback->deviceReady = true;
    throwIfFailed(ma_device_start(&playback->device), "Starting playback");

    m_playback = std::move(playback);
}

void SoundPlayer::stop() {
    m_playback.reset();
}
