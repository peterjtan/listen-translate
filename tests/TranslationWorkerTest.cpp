#include "translate/TranslationWorker.h"

#include "translate/Translator.h"

#include <condition_variable>
#include <functional>
#include <future>
#include <gtest/gtest.h>
#include <map>
#include <mutex>
#include <vector>

namespace {

// Answers from a fixed table, streaming the answer one character at a time like a model
// (never splitting a UTF-8 character, as the JSON in a real stream can't).
class FakeTranslator : public Translator {
  public:
    explicit FakeTranslator(std::map<std::string, std::string> answers) :
        m_answers(std::move(answers)) {
    }

    // Tests can control when a particular response arrives.
    std::function<void(const std::string&, const TextUpdate&)> streamAnswer;

    std::string translate(
        const std::string& text,
        const std::string&,
        const std::string&,
        const CaptionContext& shown,
        const TextUpdate& onUpdate
    ) override {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_shownTranslations[text] = shown.translation;
            m_previousCaptions[text].assign(
                shown.previousCaptions.begin(),
                shown.previousCaptions.end()
            );
            m_requested.notify_all();
        }
        const std::string& answer = m_answers.at(text);
        if (streamAnswer) {
            streamAnswer(answer, onUpdate);
            return answer;
        }
        if (!shown.translation.empty()) {
            return answer;
        }
        size_t start = 0;
        while (start < answer.size()) {
            size_t end = start + 1;
            while (end < answer.size() &&
                   (static_cast<unsigned char>(answer[end]) & 0xC0) == 0x80) {
                end++; // continuation byte of the same character
            }
            onUpdate(std::string_view(answer).substr(0, end));
            start = end;
        }
        return answer;
    }

    // What the screen showed when `text` was sent.
    std::string shownTranslationFor(const std::string& text) {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_shownTranslations[text];
    }

    std::vector<std::string> previousCaptionsFor(const std::string& text) {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_previousCaptions.at(text);
    }

    bool waitForRequest(const std::string& text, const std::string& context) {
        std::unique_lock<std::mutex> lock(m_mutex);
        return m_requested.wait_for(lock, std::chrono::seconds(5), [&]() {
            return m_shownTranslations.contains(text) && m_shownTranslations.at(text) == context;
        });
    }

  private:
    std::condition_variable m_requested;
    std::map<std::string, std::string> m_answers;
    std::mutex m_mutex;
    std::map<std::string, std::string> m_shownTranslations;
    std::map<std::string, std::vector<std::string>> m_previousCaptions;
};

// Records every translation shown, and lets the test wait for a particular one.
class RecordingListener : public PipelineListener {
  public:
    void onStatus(int, const std::string&) override {
    }
    void onCaption(int, const Caption&) override {
    }
    void onTranslation(int, uint64_t, uint64_t, const std::string& text) override {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_shown.push_back(text);
        m_changed.notify_all();
    }

    bool waitFor(const std::string& text) {
        std::unique_lock<std::mutex> lock(m_mutex);
        return m_changed.wait_for(lock, std::chrono::seconds(5), [&]() {
            return !m_shown.empty() && m_shown.back() == text;
        });
    }

    std::vector<std::string> shown() {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_shown;
    }

  private:
    std::mutex m_mutex;
    std::condition_variable m_changed;
    std::vector<std::string> m_shown;
};

} // namespace

TEST(TranslationWorker, SendsOnlyTheFivePreviousFinalizedCaptions) {
    TranslationSettings settings;
    settings.engine = TranslatorEngine::OpenAiCompatible;
    settings.translatePartials = true;
    RecordingListener listener;
    auto translator = std::make_unique<FakeTranslator>(std::map<std::string, std::string>{
        {"First.", "uno"},
        {"Second.", "dos"},
        {"Third.", "tres"},
        {"Fourth.", "cuatro"},
        {"Fifth.", "cinco"},
        {"Sixth.", "seis"},
        {"Seventh", "siete"},
        {"Seventh sentence.", "séptima frase"},
    });
    auto& fake = *translator;
    TranslationWorker worker(std::move(translator), settings, "en", 1, listener);
    worker.submit(Caption{.id = 1, .stable = "First.", .isFinal = true});
    ASSERT_TRUE(listener.waitFor("uno"));
    worker.submit(Caption{.id = 2, .stable = "Second.", .isFinal = true});
    ASSERT_TRUE(listener.waitFor("dos"));
    worker.submit(Caption{.id = 3, .stable = "Third.", .isFinal = true});
    ASSERT_TRUE(listener.waitFor("tres"));
    worker.submit(Caption{.id = 4, .stable = "Fourth.", .isFinal = true});
    ASSERT_TRUE(listener.waitFor("cuatro"));
    worker.submit(Caption{.id = 5, .stable = "Fifth.", .isFinal = true});
    ASSERT_TRUE(listener.waitFor("cinco"));
    worker.submit(Caption{.id = 6, .stable = "Sixth.", .isFinal = true});
    ASSERT_TRUE(listener.waitFor("seis"));
    worker.submit(Caption{.id = 7, .stable = "Seventh"});
    ASSERT_TRUE(listener.waitFor("siete"));
    worker.submit(Caption{.id = 7, .stable = "Seventh sentence.", .isFinal = true});
    ASSERT_TRUE(listener.waitFor("séptima frase"));

    EXPECT_TRUE(fake.previousCaptionsFor("First.").empty());
    EXPECT_EQ(
        fake.previousCaptionsFor("Sixth."),
        (std::vector<std::string>{"First.", "Second.", "Third.", "Fourth.", "Fifth."})
    );
    const std::vector<std::string> previous{"Second.", "Third.", "Fourth.", "Fifth.", "Sixth."};
    EXPECT_EQ(fake.previousCaptionsFor("Seventh"), previous);
    EXPECT_EQ(fake.previousCaptionsFor("Seventh sentence."), previous);
}

TEST(TranslationWorker, ShowsACompleteReplacement) {
    TranslationSettings settings;
    settings.translatePartials = true;
    settings.partialDebounceMs = 0;
    RecordingListener listener;
    TranslationWorker worker(
        std::make_unique<FakeTranslator>(std::map<std::string, std::string>{
            {"good morning", "buenos días"},
            {"good morning everyone", "buenos días a todos"},
        }),
        settings,
        "en",
        1,
        listener
    );

    worker.submit(Caption{.id = 7, .stable = "good morning"});
    ASSERT_TRUE(listener.waitFor("buenos días"));
    worker.submit(Caption{.id = 7, .stable = "good morning everyone"});
    ASSERT_TRUE(listener.waitFor("buenos días a todos"));

    // The first answer streams, then the replacement appears in a single update.
    const std::vector<std::string> shown = listener.shown();
    ASSERT_GE(shown.size(), 2);
    EXPECT_EQ(shown[shown.size() - 2], "buenos días");
    for (size_t index = 1; index < shown.size(); index++) {
        EXPECT_TRUE(shown[index].starts_with(shown[index - 1]))
            << "\"" << shown[index - 1] << "\" was replaced by \"" << shown[index] << "\"";
    }
}

TEST(TranslationWorker, TranslatesOnlyTheLockedWordsOfAnUnfinishedLine) {
    TranslationSettings settings;
    settings.translatePartials = true;
    settings.partialDebounceMs = 0;
    RecordingListener listener;
    // The fake translator throws for any other text, so sending the dimmed words fails the test.
    TranslationWorker worker(
        std::make_unique<FakeTranslator>(std::map<std::string, std::string>{
            {"good morning", "buenos días"},
            {"good morning everyone", "buenos días a todos"},
        }),
        settings,
        "en",
        1,
        listener
    );

    worker.submit(Caption{.id = 7, .stable = "good morning ", .tentative = "every"});
    ASSERT_TRUE(listener.waitFor("buenos días"));
    // Nothing locked yet: nothing to send.
    worker.submit(Caption{.id = 8, .tentative = "hello"});
    // A finished line is sent whole.
    worker.submit(Caption{.id = 7, .stable = "good morning everyone", .isFinal = true});
    ASSERT_TRUE(listener.waitFor("buenos días a todos"));
}

TEST(TranslationWorker, AnOlderAnswerThatArrivesLateIsNotShown) {
    TranslationSettings settings;
    settings.translatePartials = true;
    settings.partialDebounceMs = 0;
    RecordingListener listener;
    std::promise<void> olderStreamed;
    auto translator = std::make_unique<FakeTranslator>(std::map<std::string, std::string>{
        {"good morning", "A much longer outdated answer"},
        {"good morning everyone", "Buenos días"},
    });
    translator->streamAnswer = [&](const std::string& answer, const Translator::TextUpdate& send) {
        if (answer == "Buenos días") {
            send(answer);
            return;
        }
        EXPECT_TRUE(listener.waitFor("Buenos días"));
        send(answer);
        olderStreamed.set_value();
    };
    FakeTranslator& fake = *translator;
    TranslationWorker worker(std::move(translator), settings, "en", 1, listener);
    worker.submit(Caption{.id = 7, .stable = "good morning"});
    ASSERT_TRUE(fake.waitForRequest("good morning", ""));
    worker.submit(Caption{.id = 7, .stable = "good morning everyone", .isFinal = true});
    const auto timeout = std::chrono::seconds(5);
    ASSERT_EQ(olderStreamed.get_future().wait_for(timeout), std::future_status::ready);
    EXPECT_EQ(listener.shown(), std::vector<std::string>{"Buenos días"});
}

TEST(TranslationWorker, KeepsTheDisplayedLineIfAnotherInitialStreamStarts) {
    TranslationSettings settings;
    settings.translatePartials = true;
    settings.partialDebounceMs = 0;
    RecordingListener listener;
    std::promise<void> nextStarted;
    auto next = nextStarted.get_future();
    auto translator = std::make_unique<FakeTranslator>(std::map<std::string, std::string>{
        {"good morning", "Buenos días"},
        {"good morning everyone", "Buenos días a todos"},
    });
    translator->streamAnswer = [&](const std::string& answer, const Translator::TextUpdate& send) {
        if (answer == "Buenos días") {
            EXPECT_EQ(next.wait_for(std::chrono::seconds(5)), std::future_status::ready);
            send(answer);
        } else {
            nextStarted.set_value();
            EXPECT_TRUE(listener.waitFor("Buenos días"));
            send("B");
        }
    };
    auto& fake = *translator;
    TranslationWorker worker(std::move(translator), settings, "en", 1, listener);
    worker.submit(Caption{.id = 7, .stable = "good morning"});
    ASSERT_TRUE(fake.waitForRequest("good morning", ""));
    worker.submit(Caption{.id = 7, .stable = "good morning everyone", .isFinal = true});
    ASSERT_TRUE(listener.waitFor("Buenos días a todos"));
    EXPECT_EQ(listener.shown(), (std::vector<std::string>{"Buenos días", "Buenos días a todos"}));
}

TEST(TranslationWorker, SendsTheShownTranslationWithTheNextRequestForTheLine) {
    TranslationSettings settings;
    settings.translatePartials = true;
    settings.partialDebounceMs = 0;
    RecordingListener listener;
    auto translator = std::make_unique<FakeTranslator>(std::map<std::string, std::string>{
        {"good morning", "buenos días"},
        {"good morning everyone", "buenos días a todos"},
    });
    FakeTranslator& fake = *translator;
    TranslationWorker worker(std::move(translator), settings, "en", 1, listener);

    worker.submit(Caption{.id = 7, .stable = "good morning"});
    ASSERT_TRUE(listener.waitFor("buenos días"));
    worker.submit(Caption{.id = 7, .stable = "good morning everyone"});
    ASSERT_TRUE(listener.waitFor("buenos días a todos"));

    EXPECT_EQ(fake.shownTranslationFor("good morning"), "");
    EXPECT_EQ(fake.shownTranslationFor("good morning everyone"), "buenos días");
}

TEST(TranslationWorker, PassesPreviousTranslationWhenTheCaptionShrinks) {
    TranslationSettings settings;
    settings.translatePartials = true;
    settings.partialDebounceMs = 0;
    RecordingListener listener;
    auto translator = std::make_unique<FakeTranslator>(std::map<std::string, std::string>{
        {"Good morning. How are", "Buenos días. Cómo están"},
        {"Good morning.", "Buenos días."},
    });
    FakeTranslator& fake = *translator;
    TranslationWorker worker(std::move(translator), settings, "en", 1, listener);

    worker.submit(Caption{.id = 7, .stable = "Good morning. How are"});
    ASSERT_TRUE(listener.waitFor("Buenos días. Cómo están"));
    worker.submit(Caption{.id = 7, .stable = "Good morning.", .isFinal = true});
    ASSERT_TRUE(listener.waitFor("Buenos días."));

    EXPECT_EQ(fake.shownTranslationFor("Good morning."), "Buenos días. Cómo están");
}

TEST(TranslationWorker, ShowsRewrittenOpeningsWhileTheCaptionIsStillGrowing) {
    TranslationSettings settings;
    settings.translatePartials = true;
    settings.partialDebounceMs = 0;
    RecordingListener listener;
    auto translator = std::make_unique<FakeTranslator>(std::map<std::string, std::string>{
        {"we went to the park", "Fuimos al parque a pasear"},
        {"we went to the park today", "Hoy fuimos al parque"},
        {"we went to the park today together", "Todos fuimos al parque hoy"},
    });
    TranslationWorker worker(std::move(translator), settings, "en", 1, listener);

    worker.submit(Caption{.id = 7, .stable = "we went to the park"});
    ASSERT_TRUE(listener.waitFor("Fuimos al parque a pasear"));

    // Even a shorter answer must replace the previous wording once complete.
    worker.submit(Caption{.id = 7, .stable = "we went to the park today"});
    ASSERT_TRUE(listener.waitFor("Hoy fuimos al parque"));

    worker.submit(Caption{.id = 7, .stable = "we went to the park today together"});
    ASSERT_TRUE(listener.waitFor("Todos fuimos al parque hoy"));
}

TEST(TranslationWorker, AFinishedLineIsTranslatedEvenIfItsTextDidNotChange) {
    TranslationSettings settings;
    settings.translatePartials = true;
    settings.partialDebounceMs = 0;
    RecordingListener listener;
    auto translator = std::make_unique<FakeTranslator>(std::map<std::string, std::string>{
        {"we went to the park", "Fuimos al parque"},
    });
    FakeTranslator& fake = *translator;
    TranslationWorker worker(std::move(translator), settings, "en", 1, listener);

    worker.submit(Caption{.id = 7, .stable = "we went to the park"});
    ASSERT_TRUE(listener.waitFor("Fuimos al parque"));
    worker.submit(Caption{.id = 7, .stable = "we went to the park", .isFinal = true});
    EXPECT_TRUE(fake.waitForRequest("we went to the park", "Fuimos al parque"));
}
