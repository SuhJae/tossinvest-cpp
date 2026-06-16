#pragma once
#include <chrono>
#include <optional>
#include <string>
#include <string_view>

namespace toss {

/// A timestamp stored as a UTC instant. The Toss API reports times in KST
/// (+09:00); `hms_kst` renders the wall-clock time a trader expects.
///
/// NOTE (multi-OS): the implementation uses `timegm`/`gmtime_r` (POSIX). The
/// Windows port substitutes `_mkgmtime`/`gmtime_s` behind the same interface.
class DateTime {
public:
    DateTime() = default;
    explicit DateTime(std::chrono::system_clock::time_point tp) : tp_(tp) {}

    static DateTime now();
    /// Parse an RFC3339 / ISO-8601 timestamp (subsecond and offset tolerated).
    static std::optional<DateTime> parse_iso8601(std::string_view s);

    std::chrono::system_clock::time_point tp() const noexcept { return tp_; }
    std::string to_iso8601() const;
    /// "HH:MM:SS" in KST — used by the Time & Sales tape.
    std::string hms_kst() const;

private:
    std::chrono::system_clock::time_point tp_{};
};

}  // namespace toss
