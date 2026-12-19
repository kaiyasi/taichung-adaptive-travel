#pragma once

#include <string>

#include "stats/AiUsage.hpp"
#include <vector>

#include "attraction/Attraction.hpp"
#include "profile/UserProfile.hpp"
#include "route/Route.hpp"

struct TripBrief {
    std::string text;
    bool fromCloudflare = false;
};

// Two-sentence intro for the route report. Returns empty on failure.
class AiTripBrief {
public:
    AiTripBrief();

    TripBrief write(const UserProfile& profile, const Route& route,
                    const std::vector<Attraction>& attractions) const;

    const AiUsage& usage() const { return usage_; }

private:
    struct ApiReply {
        std::string body;
        bool retryable = false;
    };

    std::string accountId_;
    std::string apiToken_;
    std::string baseUrl_;
    mutable AiUsage usage_;

    ApiReply callApi(const std::string& userPrompt) const;
};
