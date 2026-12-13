#include "audio/SystemAudioCapture.h"

#include "Problems.h"

#include <cstring>
#include <optional>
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
    if (ma_pcm_rb_init(ma_format_f32, 1, s_ringBufferFrames, nullptr, nullptr, &m_ringBuffer) !=
        MA_SUCCESS) {
        throw std::runtime_error("Could not create the audio buffer");
    }
    m_ringBufferReady = true;

    if (ma_context_init(nullptr, 0, nullptr, &m_context) != MA_SUCCESS) {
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
    // Every app except this one, so the pronunciation recordings don't turn into captions.
    // (Windows 10 2004+; miniaudio ignores it when a specific device is chosen.)
    config.wasapi.loopbackProcessID = static_cast<ma_uint32>(_getpid());
    config.wasapi.loopbackProcessExclude = MA_TRUE;
    ma_device_id deviceId{};
    if (requestedDevice.has_value()) {
        deviceId = requestedDevice->id;
        config.capture.pDeviceID = &deviceId;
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

    if (ma_device_init(&m_context, &config, &m_device) != MA_SUCCESS) {
        release();
        throw std::runtime_error("Could not open audio device '" + m_deviceName + "'");
    }
    m_deviceReady = true;

    if (ma_device_start(&m_device) != MA_SUCCESS) {
        release();
        throw std::runtime_error("Could not start capturing from '" + m_deviceName + "'");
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
        ma_pcm_rb_uninit(&m_ringBuffer);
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
    const float* samples = static_cast<const float*>(input);

    // The ring buffer may hand out its free space in two pieces (when it wraps around the end),
    // so write in a loop.
    while (frameCount > 0) {
        ma_uint32 framesToWrite = frameCount;
        void* destination = nullptr;
        ma_result result =
            ma_pcm_rb_acquire_write(&self->m_ringBuffer, &framesToWrite, &destination);
        if (result != MA_SUCCESS || framesToWrite == 0) {
            return; // buffer full: the pipeline has fallen behind, so drop the rest
        }
        std::memcpy(destination, samples, framesToWrite * sizeof(float));
        ma_pcm_rb_commit_write(&self->m_ringBuffer, framesToWrite);

        samples += framesToWrite;
        frameCount -= framesToWrite;
    }
}

void SystemAudioCapture::takeSamples(std::vector<float>& samples) {
    samples.clear();

    // Same as writing: the data may come out in two pieces.
    while (true) {
        ma_uint32 framesToRead = ma_pcm_rb_available_read(&m_ringBuffer);
        if (framesToRead == 0) {
            return;
        }
        void* source = nullptr;
        ma_pcm_rb_acquire_read(&m_ringBuffer, &framesToRead, &source);
        const float* first = static_cast<const float*>(source);
        samples.insert(samples.end(), first, first + framesToRead);
        ma_pcm_rb_commit_read(&m_ringBuffer, framesToRead);
    }
}

std::vector<std::string> SystemAudioCapture::listDevices() {
    ma_context context;
    if (ma_context_init(nullptr, 0, nullptr, &context) != MA_SUCCESS) {
        return {};
    }
    std::vector<std::string> names;
    for (const ma_device_info& device : capturableDevices(context)) {
        names.push_back(device.name);
    }
    ma_context_uninit(&context);
    return names;
}
