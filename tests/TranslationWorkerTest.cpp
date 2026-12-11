#include "translate/TranslationWorker.h"

#include "translate/Translator.h"

#include <condition_variable>
#include <gtest/gtest.h>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace {

// Answers from a fixed table, streaming the answer one character at a time like a model
// (never splitting a UTF-8 character, as the JSON in a real stream can't).
class FakeTranslator : public Translator {
  public:
    explicit FakeTranslator(std::map<std::string, std::string> answers) :
        m_answers(std::move(answers)) {
    }

    std::string translate(
        const std::string& text,
        const std::string&,
        const std::string&,
        const std::string& shownTranslation,
        const TextDelta& onDelta
    ) override {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_shownTranslations[text] = shownTranslation;
        }
        if (text.starts_with("slow:")) {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
        }
        const std::string& answer = m_answers.at(text);
        size_t start = 0;
        while (start < answer.size()) {
            size_t end = start + 1;
            while (end < answer.size() &&
                   (static_cast<unsigned char>(answer[end]) & 0xC0) == 0x80) {
                end++; // continuation byte of the same character
            }
            onDelta(std::string_view(answer).substr(start, end - start));
            start = end;
        }
        return answer;
    }

    // What the screen showed when `text` was sent.
    std::string shownTranslationFor(const std::string& text) {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_shownTranslations[text];
    }

  private:
    std::map<std::string, std::string> m_answers;
    std::mutex m_mutex;
    std::map<std::string, std::string> m_shownTranslations;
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

TEST(TranslationWorker, ANewRequestForALineOnlyEverExtendsItsTranslation) {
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

    // The second request streams from nothing too, but the line must not drop back to "b",
    // "bu", ...: every update only adds to the one before.
    const std::vector<std::string> shown = listener.shown();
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
    TranslationWorker worker(
        std::make_unique<FakeTranslator>(std::map<std::string, std::string>{
            {"slow: good morning", "OLD"},
            {"slow: good morning everyone", "buenos días a todos"},
        }),
        settings,
        "en",
        1,
        listener
    );

    // Both requests run at the same time; the newer one finishes first.
    worker.submit(Caption{.id = 7, .stable = "slow: good morning"});
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    worker.submit(Caption{.id = 7, .stable = "slow: good morning everyone"});
    ASSERT_TRUE(listener.waitFor("buenos días a todos"));
    std::this_thread::sleep_for(std::chrono::milliseconds(400)); // the old answer is in by now

    EXPECT_EQ(listener.shown().back(), "buenos días a todos");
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

TEST(TranslationWorker, SendsOnlyTheFixedStartWhenWordsLeftTheLine) {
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
    std::this_thread::sleep_for(std::chrono::milliseconds(100)); // until the answer is complete
    worker.submit(Caption{.id = 7, .stable = "Good morning.", .isFinal = true});
    ASSERT_TRUE(listener.waitFor("Buenos días."));

    EXPECT_EQ(fake.shownTranslationFor("Good morning."), "Buenos días. ");
}

TEST(TranslationWorker, AnswersThatChangeTheFixedStartAreNotShown) {
    TranslationSettings settings;
    settings.translatePartials = true;
    settings.partialDebounceMs = 0;
    RecordingListener listener;
    auto translator = std::make_unique<FakeTranslator>(std::map<std::string, std::string>{
        {"we went to the park", "a b c d e f"},
        {"we went to the park today", "a b c d e f g"},
        {"we went to the park today and", "z b c d e f g h"},
        {"we went to the park today and ate", "a b c d e f g h i"},
        {"he went to the park today and ate", "y b c d e f g h i"},
    });
    TranslationWorker worker(std::move(translator), settings, "en", 1, listener);
    const auto submit = [&](const std::string& text) {
        worker.submit(Caption{.id = 7, .stable = text});
        std::this_thread::sleep_for(std::chrono::milliseconds(100)); // until it is answered
    };

    submit("we went to the park");
    submit("we went to the park today");
    submit("we went to the park today and"); // changes the start: not shown
    EXPECT_EQ(listener.shown().back(), "a b c d e f g");

    submit("we went to the park today and ate");
    EXPECT_EQ(listener.shown().back(), "a b c d e f g h i");

    submit("he went to the park today and ate"); // the words themselves were corrected: shown
    EXPECT_EQ(listener.shown().back(), "y b c d e f g h i");
}

TEST(TranslationWorker, AFinishedLineIsTranslatedEvenIfItsTextDidNotChange) {
    TranslationSettings settings;
    settings.translatePartials = true;
    settings.partialDebounceMs = 0;
    RecordingListener listener;
    auto translator = std::make_unique<FakeTranslator>(std::map<std::string, std::string>{
        {"we went to the park", "a b c d e f"},
        {"we went to the park today", "z b c d e f g"},
    });
    TranslationWorker worker(std::move(translator), settings, "en", 1, listener);

    worker.submit(Caption{.id = 7, .stable = "we went to the park"});
    std::this_thread::sleep_for(std::chrono::milliseconds(100)); // until it is answered
    worker.submit(Caption{.id = 7, .stable = "we went to the park today"});
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_EQ(listener.shown().back(), "a b c d e f"); // the second answer changed the start

    worker.submit(Caption{.id = 7, .stable = "we went to the park today", .isFinal = true});
    EXPECT_TRUE(listener.waitFor("z b c d e f g"));
}
