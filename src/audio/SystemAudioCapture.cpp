#include "audio/SystemAudioCapture.h"

#include "Problems.h"

#include <cstring>
#include <optional>
#include <spdlog/spdlog.h>
#include <stdexcept>

#ifdef _WIN32
#include <process.h> // _getpid
#endif

#ifdef __APPLE__
#include "audio/MacSystemAudioTap.h"
#endif

namespace {

// How much audio the ring buffer holds if the pipeline falls behind (2 seconds).
const ma_uint32 s_ringBufferFrames = SystemAudioCapture::s_sampleRate * 2;

bool isMonitorDevice(const std::string& name) {
    return name.find("Monitor") != std::string::npos || name.find("monitor") != std::string::npos;
}

// Lists the devices system audio can be captured from:
// output devices on Windows and macOS, "Monitor of ..." input devices on Linux.
std::vector<ma_device_info> capturableDevices(ma_context& context) {
    ma_device_info* outputDevices = nullptr;
    ma_uint32 outputCount = 0;
    ma_device_info* inputDevices = nullptr;
    ma_uint32 inputCount = 0;
    ma_result result =
        ma_context_get_devices(&context, &outputDevices, &outputCount, &inputDevices, &inputCount);
    if (result != MA_SUCCESS) {
        return {};
    }

    std::vector<ma_device_info> devices;
#ifdef __linux__
    for (ma_uint32 index = 0; index < inputCount; index++) {
        if (isMonitorDevice(inputDevices[index].name)) {
            devices.push_back(inputDevices[index]);
        }
    }
#else
    for (ma_uint32 index = 0; index < outputCount; index++) {
        devices.push_back(outputDevices[index]);
    }
#endif
    return devices;
}

std::optional<ma_device_info> findDeviceByName(ma_context& context, const std::string& name) {
    for (const ma_device_info& device : capturableDevices(context)) {
        if (name == device.name) {
            return device;
        }
    }
    return std::nullopt;
}

} // namespace

SystemAudioCapture::SystemAudioCapture(const std::string& deviceName) {
    const auto ringConfig =
        ma_audio_ring_buffer_config_init(ma_format_f32, 1, s_sampleRate, s_ringBufferFrames);
    if (ma_audio_ring_buffer_init(&ringConfig, &m_ringBuffer) != MA_SUCCESS) {
        throw std::runtime_error("Could not create the audio buffer");
    }
    m_ringBufferReady = true;

    if (ma_context_init(nullptr, &m_context) != MA_SUCCESS) {
        release();
        throw std::runtime_error("Could not initialize the audio system");
    }
    m_contextReady = true;

    // Find the requested device (if any).
    std::optional<ma_device_info> requestedDevice;
    if (!deviceName.empty()) {
        requestedDevice = findDeviceByName(m_context, deviceName);
        if (!requestedDevice.has_value()) {
            release();
            throw UserFacingError(
                "The audio source \"" + deviceName +
                    "\" isn't available. Choose another in Settings.",
                "Audio device '" + deviceName + "' not found"
            );
        }
    }

    // Choose how and from which device to record, depending on the OS.
#ifdef _WIN32
    ma_device_config config = ma_device_config_init(ma_device_type_loopback);
    ma_device_id deviceId{};
    if (requestedDevice.has_value()) {
        deviceId = requestedDevice->id;
        config.capture.pDeviceID = &deviceId;
    } else {
        // Keep pronunciation playback out of captions while other apps continue to be heard.
        config.wasapi.loopbackProcessID = static_cast<ma_uint32>(_getpid());
        config.wasapi.loopbackProcessExclude = MA_TRUE;
    }
    m_deviceName = requestedDevice.has_value() ? deviceName : "Default output";

#elif defined(__APPLE__)
    // The tap needs the UID of the output device to copy; miniaudio stores it in the device id.
    std::string outputDeviceUid = requestedDevice.has_value() ? requestedDevice->id.coreaudio : "";
    try {
        m_macTap = std::make_unique<MacSystemAudioTap>(outputDeviceUid);
    } catch (...) {
        release();
        throw;
    }
    ma_device_config config = ma_device_config_init(ma_device_type_capture);
    ma_device_id deviceId{};
    std::strncpy(
        deviceId.coreaudio,
        m_macTap->inputDeviceUid().c_str(),
        sizeof(deviceId.coreaudio) - 1
    );
    config.capture.pDeviceID = &deviceId;
    m_deviceName = requestedDevice.has_value() ? deviceName : "System audio";

#else // Linux
    if (!requestedDevice.has_value()) {
        std::vector<ma_device_info> monitors = capturableDevices(m_context);
        if (monitors.empty()) {
            release();
            throw std::runtime_error(
                "No 'Monitor of ...' audio device found (PulseAudio/PipeWire)"
            );
        }
        requestedDevice = monitors.front();
    }
    ma_device_config config = ma_device_config_init(ma_device_type_capture);
    ma_device_id deviceId = requestedDevice->id;
    config.capture.pDeviceID = &deviceId;
    m_deviceName = requestedDevice->name;
#endif

    // Ask miniaudio for audio in exactly the format the speech model wants.
    config.capture.format = ma_format_f32;
    config.capture.channels = 1;
    config.sampleRate = s_sampleRate;
    config.dataCallback = &SystemAudioCapture::onAudio;
    config.pUserData = this;
    config.pContext = &m_context;

    ma_result result = ma_device_init(&config, &m_device);
#ifdef _WIN32
    if (result != MA_SUCCESS && config.wasapi.loopbackProcessExclude) {
        spdlog::warn(
            "Couldn't exclude the app from system audio ({}). Using output loopback.",
            ma_result_description(result)
        );
        config.wasapi.loopbackProcessID = 0;
        config.wasapi.loopbackProcessExclude = MA_FALSE;
        result = ma_device_init(&config, &m_device);
    }
#endif
    if (result != MA_SUCCESS) {
        release();
        throw std::runtime_error(
            "Could not open audio device '" + m_deviceName + "': " + ma_result_description(result)
        );
    }
    m_deviceReady = true;

    result = ma_device_start(&m_device);
    if (result != MA_SUCCESS) {
        release();
        throw std::runtime_error(
            "Could not start capturing from '" + m_deviceName +
            "': " + ma_result_description(result)
        );
    }
}

SystemAudioCapture::~SystemAudioCapture() {
    release();
}

void SystemAudioCapture::release() {
    // Order matters: stop the device before freeing the buffer it writes into, and before
    // removing the macOS tap it records from.
    if (m_deviceReady) {
        ma_device_uninit(&m_device);
        m_deviceReady = false;
    }
    if (m_contextReady) {
        ma_context_uninit(&m_context);
        m_contextReady = false;
    }
#ifdef __APPLE__
    m_macTap.reset();
#endif
    if (m_ringBufferReady) {
        ma_audio_ring_buffer_uninit(&m_ringBuffer);
        m_ringBufferReady = false;
    }
}

std::string SystemAudioCapture::deviceName() const {
    return m_deviceName;
}

void SystemAudioCapture::onAudio(
    ma_device* device,
    void* /*output*/,
    const void* input,
    ma_uint32 frameCount
) {
    auto* self = static_cast<SystemAudioCapture*>(device->pUserData);
    const auto* samples = static_cast<const float*>(input);
    // A write can accept fewer frames than requested when the buffer is nearly full.
    while (frameCount > 0) {
        ma_uint32 framesWritten = 0;
        const auto result = ma_audio_ring_buffer_write_pcm_frames(
            &self->m_ringBuffer,
            samples,
            frameCount,
            &framesWritten
        );
        if (result != MA_SUCCESS || framesWritten == 0) {
            return; // buffer full: the pipeline has fallen behind, so drop the rest
        }
        if (samples != nullptr) {
            samples += framesWritten;
        }
        frameCount -= framesWritten;
    }
}

void SystemAudioCapture::takeSamples(std::vector<float>& samples) {
    samples.clear();

    while (true) {
        void* source = nullptr;
        const auto framesToRead =
            ma_audio_ring_buffer_map_consume(&m_ringBuffer, s_ringBufferFrames, &source);
        if (framesToRead == 0) {
            return;
        }
        const float* first = static_cast<const float*>(source);
        samples.insert(samples.end(), first, first + framesToRead);
        ma_audio_ring_buffer_unmap_consume(&m_ringBuffer, framesToRead);
    }
}

std::vector<std::string> SystemAudioCapture::listDevices() {
    ma_context context;
    if (ma_context_init(nullptr, &context) != MA_SUCCESS) {
        return {};
    }
    std::vector<std::string> names;
    for (const ma_device_info& device : capturableDevices(context)) {
        names.push_back(device.name);
    }
    ma_context_uninit(&context);
    return names;
}
