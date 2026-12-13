#pragma once

// Plays a short sound file (MP3, WAV, FLAC) from memory on the default output device, with
// miniaudio. Used for the pronunciation recordings in the dictionary window.

#include <cstdint>
#include <memory>
#include <miniaudio.h>
#include <vector>

class SoundPlayer {
  public:
    // Stops what is playing and plays `file`.
    // Throws UserFacingError if the file can't be decoded or the device can't be opened.
    void play(std::vector<uint8_t> file);

    void stop();

  private:
    // One sound being played: the file, miniaudio's decoder reading it, and the output device.
    struct Playback {
        std::vector<uint8_t> file; // the decoder reads from here
        ma_decoder decoder{};
        ma_device device{};
        bool decoderReady = false;
        bool deviceReady = false;

        // Stops the device (waiting for its thread) and releases the decoder.
        ~Playback();
    };

    // On the heap: miniaudio keeps pointers to the decoder and the device while playing, so
    // they must not move.
    std::unique_ptr<Playback> m_playback;
};
