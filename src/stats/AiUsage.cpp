#include "stats/AiUsage.hpp"

#include <nlohmann/json.hpp>

void AiUsage::recordReply(const std::string& body) {
    ++calls;
    if (body.empty()) return;
    ++answered;
    try {
        const nlohmann::json outer = nlohmann::json::parse(body);
        if (!outer.contains("result") || !outer["result"].is_object()) return;
        const nlohmann::json& result = outer["result"];
        if (!result.contains("usage") || !result["usage"].is_object()) return;
        const nlohmann::json& usage = result["usage"];
        if (usage.contains("prompt_tokens") && usage["prompt_tokens"].is_number()) {
            promptTokens += usage["prompt_tokens"].get<long>();
        }
        if (usage.contains("completion_tokens") && usage["completion_tokens"].is_number()) {
            completionTokens += usage["completion_tokens"].get<long>();
        }
        if (usage.contains("neurons") && usage["neurons"].is_number()) {
            neurons += usage["neurons"].get<double>();
        }
    } catch (...) {
    }
}

void AiUsage::add(const AiUsage& other) {
    calls += other.calls;
    answered += other.answered;
    promptTokens += other.promptTokens;
    completionTokens += other.completionTokens;
    neurons += other.neurons;
    fallbackQuestions += other.fallbackQuestions;
    for (const std::string& reason : other.failures) noteFailure(reason);
}

void AiUsage::noteFailure(const std::string& reason) {
    constexpr std::size_t kMaxFailures = 12;
    if (failures.size() < kMaxFailures) failures.push_back(reason);
}
