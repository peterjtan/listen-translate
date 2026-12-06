#include "Problems.h"

#include "translate/Translator.h"

#include <gtest/gtest.h>
#include <string>
#include <vector>

namespace {

struct Shown {
    bool isError = false;
    std::string summary;
};

// Collects what would be shown on screen, and stops collecting when the test ends.
class ProblemsTest : public ::testing::Test {
  protected:
    void SetUp() override {
        setProblemHandler([&](bool isError, const std::string& summary) {
            m_shown.push_back({isError, summary});
        });
    }

    void TearDown() override {
        setProblemHandler({});
    }

    std::vector<Shown> m_shown;
};

} // namespace

TEST_F(ProblemsTest, ShowsOnlyTheSummary) {
    reportError("Couldn't save the settings.", "/data/settings.json: Permission denied");

    ASSERT_EQ(m_shown.size(), 1u);
    EXPECT_TRUE(m_shown[0].isError);
    EXPECT_EQ(m_shown[0].summary, "Couldn't save the settings.");
}

TEST_F(ProblemsTest, TellsWarningsFromErrors) {
    reportWarning("Translation failed.");

    ASSERT_EQ(m_shown.size(), 1u);
    EXPECT_FALSE(m_shown[0].isError);
}

TEST(Problems, KeepsProblemsUntilAHandlerIsSet) {
    reportWarning("Couldn't read the settings file, so the defaults are used.", "parse error");

    std::vector<std::string> shown;
    setProblemHandler([&](bool, const std::string& summary) {
        shown.push_back(summary);
    });
    setProblemHandler({});

    ASSERT_EQ(shown.size(), 1u);
    EXPECT_EQ(shown[0], "Couldn't read the settings file, so the defaults are used.");
}

TEST(UserFacingError, KeepsSummaryAndDetailsApart) {
    UserFacingError error("Translation failed: the API key was rejected.", "HTTP 401 {...}");

    EXPECT_EQ(error.summary(), "Translation failed: the API key was rejected.");
    EXPECT_STREQ(error.what(), "HTTP 401 {...}");
}

TEST(TranslationFailureSummary, ExplainsCommonHttpProblems) {
    EXPECT_EQ(translationFailureSummary(401), "Translation failed: the API key was rejected.");
    EXPECT_EQ(
        translationFailureSummary(0),
        "Translation failed: can't reach the translation server."
    );
    EXPECT_EQ(
        translationFailureSummary(429),
        "Translation failed: too many requests, or out of quota."
    );
}
