#pragma once

#include <string>
#include <vector>

// From result.usage in Workers AI responses.
struct AiUsage {
    int calls = 0;
    int answered = 0;
    long promptTokens = 0;
    long completionTokens = 0;
    double neurons = 0.0;
    int fallbackQuestions = 0;
    // e.g. "Q5 http 503"
    std::vector<std::string> failures;

    void recordReply(const std::string& body);
    void add(const AiUsage& other);
    void noteFailure(const std::string& reason);
};
