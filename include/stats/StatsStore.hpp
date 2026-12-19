#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

// Append-only JSONL log under STATS_DIR. No-op when unset. No IPs stored.
class StatsStore {
public:
    static StatsStore fromEnvironment();

    bool enabled() const { return !dir_.empty(); }
    void append(const nlohmann::json& event) const;
    // 0 on failure.
    long nextFeedbackId() const;
    std::vector<nlohmann::json> readAll() const;

    static std::string newSessionId();
    static long now();

private:
    std::string dir_;
};
