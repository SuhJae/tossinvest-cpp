#include "toss/client/credentials.hpp"

#include <cstdlib>

namespace toss {

Result<Credentials> Credentials::from_env() {
    const char* id = std::getenv("TOSSINVEST_CLIENT_ID");
    const char* secret = std::getenv("TOSSINVEST_CLIENT_SECRET");
    if (id == nullptr || *id == '\0' || secret == nullptr || *secret == '\0') {
        return make_error(ErrorKind::Auth,
                          "TOSSINVEST_CLIENT_ID / TOSSINVEST_CLIENT_SECRET not set");
    }
    return Credentials{id, secret};
}

}  // namespace toss
