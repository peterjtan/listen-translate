#pragma once

#include <chrono>
#include <optional>

template <typename Session> Session& translationSession() {
    using clock = std::chrono::steady_clock;

    constexpr auto lifetime = std::chrono::minutes{10};
    thread_local std::optional<Session> session;
    thread_local clock::time_point expiresAt;

    const auto now = clock::now();
    if (!session || now >= expiresAt) {
        session.emplace();
        expiresAt = now + lifetime;
    }
    return *session;
}
