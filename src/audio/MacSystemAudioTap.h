#pragma once

// macOS only. Creates a virtual input device that carries the system audio, so miniaudio can
// record it like a microphone (miniaudio can't capture system audio on macOS by itself).
//
// Uses a Core Audio "process tap" (macOS 14.2+). The first time, macOS asks the user for
// "System Audio Recording" permission.

#include <cstdint>
#include <string>

class MacSystemAudioTap {
  public:
    // `outputDeviceUid`: the output device whose audio to copy, or empty for all system audio.
    // Throws std::runtime_error on failure.
    explicit MacSystemAudioTap(const std::string& outputDeviceUid);

    // Removes the virtual device.
    ~MacSystemAudioTap();

    MacSystemAudioTap(const MacSystemAudioTap&) = delete;
    MacSystemAudioTap& operator=(const MacSystemAudioTap&) = delete;

    // The UID of the virtual input device, to open with miniaudio.
    std::string inputDeviceUid() const;

  private:
    uint32_t m_tap = 0;
    uint32_t m_aggregateDevice = 0;
    std::string m_inputDeviceUid;
};
