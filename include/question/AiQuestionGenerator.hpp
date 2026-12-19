#pragma once

#include <array>
#include <string>
#include <vector>

#include "question/Question.hpp"
#include "stats/AiUsage.hpp"

enum class QuestionGenerationSource {
    CLOUDFLARE,
    LOCAL_FALLBACK
};

class AiQuestionGenerator {
public:
    AiQuestionGenerator();

    // Falls back to the local question on failure.
    QuestionGenerationSource generate(Question& question, int questionNumber,
                                      const std::string& theme);

    // False after quota exhaustion, 401/403, or when not configured.
    const AiUsage& usage() const { return usage_; }

    std::string themeTitle() const;
    std::string sceneLine() const;

    bool providerAvailable() const {
        return !providerDisabled_ && !accountId_.empty() && !apiToken_.empty();
    }

private:
    struct ApiReply {
        std::string body;
        // Reached the server but timed out.
        bool retryable = false;
        std::string error;
        bool quotaExhausted = false;
        bool authRefused = false;
    };

    std::string accountId_;
    std::string apiToken_;
    std::string baseUrl_;
    std::vector<std::string> previousQuestions_;
    bool providerDisabled_;
    // After 3 connection failures in a row, skip AI for the next 2 questions.
    int transportFailureStreak_ = 0;
    int skipQuestions_ = 0;
    AiUsage usage_;
    std::vector<std::string> previousScenarios_;
    int themeIndex_ = 0;
    std::array<int, 13> formSequence_{};
    static const std::string kModel;

    int formIndexFor(int questionNumber) const;
    std::string buildUserPrompt(const Question& question,
                                int questionNumber,
                                const std::string& theme) const;
    ApiReply callApi(const std::string& userPrompt) const;
    bool fillFromResponse(const std::string& body, Question& question) const;
    void fillFromFallback(Question& question, int questionNumber) const;
    static std::string describeOption(const QuestionOption& option);
    static std::string activityDescription(InterestDimension dim);
    static double optionValue(const QuestionOption& option,
                              InterestDimension dim);
    static bool containsDecimal(const std::string& text);
};
