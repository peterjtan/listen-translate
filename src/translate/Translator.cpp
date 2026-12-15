#include "translate/Translator.h"

#include "Settings.h"
#include "translate/GoogleTranslator.h"
#include "translate/OpenAiCompatibleTranslator.h"

std::unique_ptr<Translator> createTranslator(const TranslationSettings& settings) {
    switch (settings.engine) {
    case TranslatorEngine::None:
        return nullptr;

    case TranslatorEngine::Google:
        return std::make_unique<GoogleTranslator>(settings.googleApiKey);

    case TranslatorEngine::OpenAiCompatible:
        if (settings.missingRequiredOpenAiFields()) {
            return nullptr;
        }
        return std::make_unique<OpenAiCompatibleTranslator>(
            settings.openAiBaseUrl,
            settings.openAiModel,
            settings.openAiResponsesFields
        );
    }
    return nullptr;
}

std::string translationFailureSummary(long httpStatus) {
    if (httpStatus == 0) {
        return "Translation failed: can't reach the translation server.";
    }
    if (httpStatus == 401 || httpStatus == 403) {
        return "Translation failed: the API key was rejected.";
    }
    if (httpStatus == 400 || httpStatus == 404) {
        return "Translation failed: check the translation settings (address and model).";
    }
    if (httpStatus == 429) {
        return "Translation failed: too many requests, or out of quota.";
    }
    if (httpStatus >= 500) {
        return "Translation failed: the translation service has a problem.";
    }
    return "Translation failed.";
}

std::string trimmedText(std::string_view text) {
    constexpr std::string_view whitespace = " \t\r\n";
    const size_t first = text.find_first_not_of(whitespace);
    if (first == std::string_view::npos) {
        return "";
    }
    const size_t last = text.find_last_not_of(whitespace);
    return std::string(text.substr(first, last - first + 1));
}
