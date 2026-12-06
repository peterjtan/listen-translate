#pragma once

// Translation through the OpenAI Responses API (POST <base URL>/responses), streamed. Works
// with OpenAI and the providers that offer the same API.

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
    std::string m_baseUrl;
    std::string m_model;
    nlohmann::json m_requestFields;
    liboai::Responses m_responses;
};
