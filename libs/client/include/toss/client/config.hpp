#pragma once
#include <cstdint>
#include <string>

namespace toss {

/// Client configuration. Defaults match the Toss Securities Open API.
struct ClientConfig {
    std::string base_url = "https://openapi.tossinvest.com";
    /// Refresh the access token this many seconds before its expiry.
    std::int64_t token_skew_s = 60;
    /// Conservative client-side request rate (requests/second) and burst.
    double rate_per_sec = 8.0;
    double rate_burst = 8.0;
};

}  // namespace toss
