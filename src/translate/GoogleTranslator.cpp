#include "translate/GoogleTranslator.h"

#include "Problems.h"

#include <cpr/cpr.h>
#include <nlohmann/json.hpp>

GoogleTranslator::GoogleTranslator(std::string apiKey) :
    m_apiKey(std::move(apiKey)) {
}

std::string GoogleTranslator::translate(
    const std::string& text,
    const std::string& source,
    const std::string& target,
    const std::string&, // Google gives one fixed translation per text anyway
    const TextDelta&    // and answers in one piece
) {
    nlohmann::json requestBody = {
        {"q", text},
        {"source", source},
        {"target", target},
        {"format", "text"},
    };

    cpr::Response response = cpr::Post(
        cpr::Url{"https://translation.googleapis.com/language/translate/v2"},
        cpr::Header{
            {"x-goog-api-key", m_apiKey},
            {"Content-Type", "application/json"},
        },
        cpr::Body{requestBody.dump()},
        cpr::Timeout{10000}
    );

    if (response.status_code != 200) {
        throw UserFacingError(
            translationFailureSummary(response.status_code),
            "Google Translate: HTTP " + std::to_string(response.status_code) + " " +
                response.error.message + " " + response.text
        );
    }

    // Response body: {"data": {"translations": [{"translatedText": "..."}]}}
    nlohmann::json responseBody = nlohmann::json::parse(response.text);
    const nlohmann::json& translations = responseBody["data"]["translations"];
    if (translations.empty()) {
        throw UserFacingError("Translation failed.", "Google Translate returned no translation");
    }
    return trimmedText(translations[0]["translatedText"].get<std::string>());
}
