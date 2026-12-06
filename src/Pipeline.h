#pragma once

// Connects the pieces: audio capture -> speech recognizer -> stabilizer -> translator -> UI.
//
// Threads involved:
// - The audio thread (owned by miniaudio) writes captured audio into SystemAudioCapture's ring
//   buffer. It never blocks.
// - The pipeline thread (started here) owns the recognizer. Every `updateIntervalMs` it takes
//   the new audio, gives it to the recognizer, and reports the stabilized result.
// - The translation thread (TranslationWorker) does the slow HTTP calls.
//
// Each thread owns its own objects; they only talk through buffers, queues and the listener.

#include "PipelineListener.h"
#include "Settings.h"

#include <atomic>
#include <thread>

class SpeechRecognizer;
class Stabilizer;
class TranslationWorker;

class Pipeline {
  public:
    // Starts the pipeline thread right away.
    Pipeline(int id, const Settings& settings, PipelineListener& listener);

    // Stops capture and recognition and waits for the threads to finish.
    ~Pipeline();

    Pipeline(const Pipeline&) = delete;
    Pipeline& operator=(const Pipeline&) = delete;

    // While paused, captured audio is thrown away.
    void setPaused(bool paused);

  private:
    // The pipeline thread's main function.
    void run();
    void runUntilStopped();
    void pollRecognizer(
        SpeechRecognizer& recognizer,
        Stabilizer& stabilizer,
        TranslationWorker* translationWorker
    );

    int m_id;
    Settings m_settings;
    PipelineListener& m_listener;

    // Only used by the pipeline thread: true while the recognizer keeps failing.
    bool m_recognizerFailing = false;

    // Flags set by the UI thread and read by the other threads.
    std::atomic<bool> m_paused = false;
    std::atomic<bool> m_stopRequested = false;

    // Declared last so everything above exists before the thread starts.
    std::thread m_thread;
};
