#pragma once

// Google Cloud Translation API, version 2, with API-key authentication.
// Docs: https://cloud.google.com/translate/docs/reference/rest/v2/translate

#include "translate/Translator.h"

class GoogleTranslator : public Translator {
  public:
    explicit GoogleTranslator(std::string apiKey);

    std::string translate(
        const std::string& text,
        const std::string& source,
        const std::string& target,
        const std::string& shownTranslation,
        const TextDelta& onDelta = {}
    ) override;

  private:
    std::string m_apiKey;
};
