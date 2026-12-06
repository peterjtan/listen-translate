#pragma once

// Problems the user should know about, shown briefly on screen.
//
// Each problem has two parts:
// - `summary`: one short, plain-language sentence for the screen, ideally saying what to do
//   ("Translation failed: the API key was rejected.").
// - `details`: the technical part (error codes, server replies, file paths). It goes only to
//   the log file (data/logs/listen-translate.log), together with the summary.
//
// Use reportError / reportWarning for anything the user should see. Plain spdlog calls only go
// to the log.

#include <functional>
#include <stdexcept>
#include <string>

void reportError(const std::string& summary, const std::string& details = "");
void reportWarning(const std::string& summary, const std::string& details = "");

// Receives each reported problem's summary. Called on whichever thread reported it.
using ProblemHandler = std::function<void(bool isError, const std::string& summary)>;

// Problems reported before a handler is set (e.g. while loading settings at startup) are kept
// and delivered as soon as one is set. An empty handler stops delivery.
void setProblemHandler(ProblemHandler handler);

// An exception that carries a summary for the user; what() returns the technical details.
// Throw it where you know what went wrong in user terms; whoever catches it passes both parts
// to reportError / reportWarning.
class UserFacingError : public std::runtime_error {
  public:
    UserFacingError(std::string summary, const std::string& details);

    const std::string& summary() const;

  private:
    std::string m_summary;
};
