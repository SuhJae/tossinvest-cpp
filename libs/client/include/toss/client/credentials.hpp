#pragma once
#include <string>

#include "toss/model/error.hpp"

namespace toss {

/// OAuth2 client-credentials. The secret is held in-process only.
struct Credentials {
    std::string client_id;
    std::string client_secret;

    /// Read from the TOSSINVEST_CLIENT_ID / TOSSINVEST_CLIENT_SECRET environment
    /// variables.
    static Result<Credentials> from_env();
};

}  // namespace toss
