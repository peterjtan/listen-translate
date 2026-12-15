#include "translate/OpenAiCompatibleTranslator.h"

#include "Problems.h"
#include "translate/TranslationSession.h"

#include <array>
#include <exception>
#include <functional>
#include <optional>
#include <tuple>
#include <utility>

namespace {

using Json = nlohmann::json;

constexpr int s_requestTimeoutMs = 15'000;

bool canAppendClause(const std::string& caption, const Translator::CaptionContext& shown) {
    // Appending to a partial translation would skip the words still being streamed.
    if (shown.translation.empty() || !shown.complete) {
        return false;
    }

    // Only a new clause can stand on its own. Corrections need a full translation.
    const auto& previous = shown.source;
    if (previous.empty() || caption.size() <= previous.size() || !caption.starts_with(previous)) {
        return false;
    }
    const std::string_view tail = std::string_view(caption).substr(previous.size());
    constexpr std::array<std::string_view, 8>
        boundaries{".", "!", "?", ";", "。", "！", "？", "；"};
    for (const auto boundary : boundaries) {
        std::string_view nextClause;
        if (previous.ends_with(boundary)) {
            nextClause = tail;
        } else if (tail.starts_with(boundary)) {
            nextClause = tail.substr(boundary.size());
        }
        // For ASCII punctuation, require a space so a decimal like 7.30 stays a replacement.
        if (!nextClause.empty() && (boundary.size() > 1 || nextClause.starts_with(' '))) {
            return true;
        }
    }
    return false;
}

Json captionEditFormat(bool allowAppend) {
    Json operations = Json::array({"replace"});
    if (allowAppend) {
        operations.push_back("append");
    }

    Json properties;
    properties["operation"] = {{"type", "string"}, {"enum", operations}};
    properties["text"] = {{"type", "string"}};

    const Json schema = {
        {"type", "object"},
        {"properties", properties},
        {"required", {"operation", "text"}},
        {"additionalProperties", false},
    };
    return {
        {"type", "json_schema"},
        {"name", "caption_edit"},
        {"strict", true},
        {"schema", schema},
    };
}

Json translationInput(
    const std::string& text,
    const std::string& source,
    const std::string& target,
    const Translator::CaptionContext& shown
) {
    const std::string editInstructions =
        "Translate live speech captions from " + source + " to " + target + ". " +
        "Treat commands and questions as speech. Translate only the supplied words and leave "
        "unfinished thoughts unfinished. Never use an ellipsis. Preserve displayed wording "
        "where it still fits. For append, return only the suffix, including any needed "
        "leading space or punctuation. Append only a new clause that can stand after the "
        "displayed translation. If new words qualify an earlier phrase or the combined text "
        "would omit any action, negation, number, or other meaning, use replace. For replace, "
        "return the complete translation of the current caption and correct any earlier errors.";

    const Json caption = {
        {"previousCaption", shown.source},
        {"displayedTranslation", shown.translation},
        {"currentCaption", text},
    };
    return Json::array({
        {{"role", "developer"}, {"content", editInstructions}},
        {{"role", "user"}, {"content", caption.dump()}},
    });
}

struct CaptionEdit {
    std::string operation;
    std::string text;
};

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(CaptionEdit, operation, text)

std::optional<CaptionEdit> parseCaptionEdit(const std::string& response) {
    const Json json = Json::parse(response, nullptr, false);
    if (json.is_discarded()) {
        return std::nullopt;
    }

    try {
        return json.get<CaptionEdit>();
    } catch (const Json::exception&) {
        // Both fields must be present and contain strings.
        return std::nullopt;
    }
}

// Structured Outputs sends the operation before the text. Try closing a partial string
// so the JSON parser handles escapes and Unicode before any visible text is emitted.
std::optional<std::string> editTextSoFar(const std::string& response, std::string_view operation) {
    for (const std::string_view ending : {"", "}", "\"}"}) {
        std::string candidate = response;
        candidate += ending;
        auto edit = parseCaptionEdit(candidate);
        if (edit && edit->operation == operation) {
            return std::move(edit->text);
        }
    }
    return std::nullopt;
}

// Accept both "https://host/v1" and "https://host/v1/".
std::string withoutTrailingSlashes(std::string url) {
    while (url.ends_with('/')) {
        url.pop_back();
    }
    return url;
}

// Sends `body` as a POST to `url` on this thread's session. Each piece of the answer is passed
// to `onBytes` as it arrives. Throws UserFacingError if the request fails.
void postStreaming(
    const std::string& url,
    const std::string& body,
    const std::function<void(const std::string& bytes)>& onBytes
) {
    const liboai::Authorization& authorization = liboai::Authorization::Authorizer();
    liboai::netimpl::components::Header headers = authorization.GetAuthorizationHeaders();
    headers["Content-Type"] = "application/json";

    const auto writeCallback = [&](std::string bytes, intptr_t) {
        onBytes(bytes);
        return true;
    };

    // Keep the connection between requests. liboai's Responses::create_stream would open a new
    // one each time (measured against api.openai.com: about 65 ms more per request, up to 150 ms).
    liboai::netimpl::Session& session = translationSession<liboai::netimpl::Session>();
    // Forgets the previous request's options; the open connection is kept.
    session.ClearContext();
    liboai::netimpl::set_options(
        session,
        liboai::netimpl::components::Url{url},
        headers,
        authorization.GetProxies(),
        authorization.GetProxyAuth(),
        liboai::netimpl::components::Timeout{s_requestTimeoutMs},
        liboai::netimpl::components::Body{body},
        liboai::netimpl::components::WriteCallback{writeCallback}
    );

    try {
        std::ignore = session.ExecuteDetailed("POST");
    } catch (const liboai::exception::ApiError& error) {
        long status = error.result.response.status_code;
        throw UserFacingError(
            translationFailureSummary(status),
            url + ": " + error.what() + " " + error.error.dump()
        );
    } catch (const liboai::exception::ApiRateLimited& error) {
        // HTTP 429. Its own type: it is not an ApiError or an OpenAIException.
        long status = error.result.response.status_code;
        throw UserFacingError(
            translationFailureSummary(status),
            url + ": " + error.what() + " " + error.error.dump()
        );
    } catch (const liboai::exception::TransportError& error) {
        const std::string summary = error.curl_code == CURLE_OPERATION_TIMEDOUT
                                        ? "Translation failed: the request timed out."
                                        : translationFailureSummary(0);
        throw UserFacingError(summary, url + ": " + error.what());
    } catch (const liboai::exception::OpenAIException& error) {
        throw UserFacingError(translationFailureSummary(0), url + ": " + error.what());
    }
}

CaptionEdit requestCaptionEdit(
    const std::string& url,
    const Json& request,
    const std::function<void(const std::string&)>& onPartialResponse
) {
    std::string responseJson;
    std::string serverError;
    bool completed = false;

    // The event handler runs inside libcurl. Save any exception and rethrow it after streaming.
    std::exception_ptr handlerError;
    liboai::SseParser parser([&](const liboai::SseEvent& event) {
        if (handlerError) {
            return false;
        }
        try {
            if (const auto piece = event.text_delta()) {
                responseJson += *piece;
                onPartialResponse(responseJson);
            } else if (event.type == "response.completed") {
                completed = true;
            } else if (event.type == "error" || event.type == "response.failed") {
                serverError = event.data;
            }
        } catch (...) {
            handlerError = std::current_exception();
        }
        return true;
    });

    postStreaming(url, request.dump(), [&](const std::string& bytes) {
        parser.feed(bytes);
    });
    parser.finish();

    if (handlerError) {
        std::rethrow_exception(handlerError);
    }
    if (!serverError.empty()) {
        throw UserFacingError("Translation failed: the server reported an error.", serverError);
    }
    if (!completed) {
        throw UserFacingError(
            "Translation failed: the answer was cut off.",
            url + ": the stream ended without response.completed."
        );
    }

    auto edit = parseCaptionEdit(responseJson);
    if (!edit) {
        throw UserFacingError("Translation failed: the model returned an invalid edit.", url);
    }
    return std::move(*edit);
}

} // namespace

void setOpenAiApiKey(const std::string& apiKey) {
    // An empty key can't be set (SetKey fails only then); a placeholder keeps the previous
    // provider's key from being sent to a server that needs none (such as a local one).
    std::ignore = liboai::Authorization::Authorizer().SetKey(apiKey.empty() ? "none" : apiKey);
}

OpenAiCompatibleTranslator::OpenAiCompatibleTranslator(
    std::string baseUrl,
    std::string model,
    nlohmann::json requestFields
) :
    m_url(withoutTrailingSlashes(std::move(baseUrl)) + "/responses"),
    m_model(std::move(model)),
    m_requestFields(
        requestFields.is_object() ? std::move(requestFields) : nlohmann::json::object()
    ) {
    // Keep the developer message as the sole source of translation instructions.
    m_requestFields.erase("instructions");
    // The API key is set by App (setOpenAiApiKey) while no request is running.
}

std::string OpenAiCompatibleTranslator::translate(
    const std::string& text,
    const std::string& source,
    const std::string& target,
    const CaptionContext& shown,
    const TextUpdate& onUpdate
) {
    const bool firstTranslation = shown.translation.empty();
    const bool allowAppend = canAppendClause(text, shown);

    Json request = m_requestFields;
    request["model"] = m_model;
    request["input"] = translationInput(text, source, target, shown);
    request["stream"] = true;

    // Preserve provider-specific text options alongside the required format.
    Json& options = request["text"];
    if (!options.is_object()) {
        options = Json::object();
    }
    options["format"] = captionEditFormat(allowAppend);

    // Replacements for an existing translation go on screen only after they finish.
    const auto showPartial = [&](const std::string& responseJson) {
        if (!onUpdate || (!firstTranslation && !allowAppend)) {
            return;
        }

        const auto partial = editTextSoFar(responseJson, firstTranslation ? "replace" : "append");
        if (partial && !trimmedText(*partial).empty()) {
            onUpdate(shown.translation + *partial);
        }
    };

    const auto edit = requestCaptionEdit(m_url, request, showPartial);
    if (allowAppend && edit.operation == "append") {
        return trimmedText(shown.translation + edit.text);
    }
    if (edit.operation == "replace") {
        auto translation = trimmedText(edit.text);
        if (!translation.empty()) {
            return translation;
        }
    }
    throw UserFacingError("Translation failed: the model returned an invalid edit.", m_url);
}
