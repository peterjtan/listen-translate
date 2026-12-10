#pragma once

// Translation through the OpenAI Responses API (POST <base URL>/responses), streamed. Works
// with OpenAI and the providers that offer the same API. Each calling thread keeps its HTTP
// connection open between requests.

#include "translate/Translator.h"

#include <liboai.h>
#include <nlohmann/json.hpp>

class OpenAiCompatibleTranslator : public Translator {
  public:
    // `requestFields` are added to every request (see TranslationSettings::openAiResponsesFields).
    OpenAiCompatibleTranslator(
        std::string baseUrl,
        std::string apiKey,
        std::string model,
        nlohmann::json requestFields
    );

    std::string translate(
        const std::string& text,
        const std::string& source,
        const std::string& target,
        const std::string& shownTranslation,
        const TextDelta& onDelta = {}
    ) override;

  private:
    std::string m_url; // <base URL>/responses
    std::string m_model;
    nlohmann::json m_requestFields;
};
