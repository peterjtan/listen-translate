#include "Problems.h"

#include <mutex>
#include <spdlog/spdlog.h>
#include <vector>

namespace {

struct Problem {
    bool isError = false;
    std::string summary;
};

// Problems can be reported from any thread.
std::mutex s_mutex;
ProblemHandler s_handler;
std::vector<Problem> s_pending;

void report(bool isError, const std::string& summary, const std::string& details) {
    auto level = isError ? spdlog::level::err : spdlog::level::warn;
    if (details.empty()) {
        spdlog::log(level, "{}", summary);
    } else {
        spdlog::log(level, "{} Details: {}", summary, details);
    }

    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_handler) {
        s_handler(isError, summary);
    } else {
        s_pending.push_back(Problem{isError, summary});
    }
}

} // namespace

void reportError(const std::string& summary, const std::string& details) {
    report(true, summary, details);
}

void reportWarning(const std::string& summary, const std::string& details) {
    report(false, summary, details);
}

void setProblemHandler(ProblemHandler handler) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_handler = std::move(handler);
    if (s_handler) {
        for (const Problem& problem : s_pending) {
            s_handler(problem.isError, problem.summary);
        }
        s_pending.clear();
    }
}

UserFacingError::UserFacingError(std::string summary, const std::string& details) :
    std::runtime_error(details),
    m_summary(std::move(summary)) {
}

const std::string& UserFacingError::summary() const {
    return m_summary;
}
