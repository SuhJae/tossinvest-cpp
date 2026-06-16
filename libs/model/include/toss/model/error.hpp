#pragma once
#include <expected>
#include <string>
#include <utility>

namespace toss {

/// Coarse error category, mirroring the Rust client's error taxonomy.
enum class ErrorKind {
    Parse,        ///< malformed input (e.g. decimal/date string)
    Network,      ///< transport-level failure
    Auth,         ///< OAuth2 / token failure
    Api,          ///< well-formed API error envelope
    Decode,       ///< response body did not match the expected shape
    RateLimited,  ///< local or server rate limit
    Internal,     ///< unexpected / bug
};

/// A non-throwing error value carried by `Result<T>`.
struct Error {
    ErrorKind kind = ErrorKind::Internal;
    std::string message;
};

/// The project-wide result type. No exceptions cross library API boundaries.
template <class T>
using Result = std::expected<T, Error>;

/// Convenience for returning an error from a `Result<T>` function.
inline std::unexpected<Error> make_error(ErrorKind kind, std::string message) {
    return std::unexpected(Error{kind, std::move(message)});
}

}  // namespace toss
