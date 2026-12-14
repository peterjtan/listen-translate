#pragma once

// Captures system audio ("what you hear") with miniaudio, already converted to what the speech
// model wants: 16 kHz, mono, 32-bit float. miniaudio does the resampling and channel mixing.
//
// Where the system audio comes from:
// - Windows: miniaudio's WASAPI process loopback for the default source, or output loopback.
// - Linux:   the PulseAudio/PipeWire input device named "Monitor of ...".
// - macOS:   miniaudio can't record system audio by itself, so MacSystemAudioTap first creates
//            a virtual input device carrying it, which miniaudio then records like a microphone.
//
// The audio thread writes into miniaudio's lock-free audio ring buffer; the pipeline
// thread empties it with takeSamples(). No locks or memory allocation on the audio thread.

#include <cstdint>
#include <memory>
#include <miniaudio.h>
#include <string>
#include <vector>

#ifdef __APPLE__
class MacSystemAudioTap;
#endif

class SystemAudioCapture {
  public:
    static constexpr uint32_t s_sampleRate = 16000;

    // Starts capturing. `deviceName` is a name from listDevices(), or empty for the system
    // default. Throws std::runtime_error if capture can't start.
    explicit SystemAudioCapture(const std::string& deviceName);

    // Stops capturing.
    ~SystemAudioCapture();

    SystemAudioCapture(const SystemAudioCapture&) = delete;
    SystemAudioCapture& operator=(const SystemAudioCapture&) = delete;

    std::string deviceName() const;

    // Replaces the contents of `samples` with everything captured since the last call.
    void takeSamples(std::vector<float>& samples);

    // Names of the devices that can be captured, for the settings dropdown.
    static std::vector<std::string> listDevices();

  private:
    // Called by miniaudio on its audio thread with each chunk of captured audio.
    static void onAudio(ma_device* device, void* output, const void* input, ma_uint32 frameCount);

    // Frees whatever was set up so far (used by the destructor, and if the constructor fails).
    void release();

    std::string m_deviceName;
    ma_audio_ring_buffer m_ringBuffer{};
    ma_context m_context{};
    ma_device m_device{};
    bool m_ringBufferReady = false;
    bool m_contextReady = false;
    bool m_deviceReady = false;

#ifdef __APPLE__
    // The virtual input device carrying system audio.
    std::unique_ptr<MacSystemAudioTap> m_macTap;
#endif
};
