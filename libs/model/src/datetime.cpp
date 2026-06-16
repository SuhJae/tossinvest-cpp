#include "toss/model/datetime.hpp"

#include <cstdio>
#include <ctime>

namespace toss {

DateTime DateTime::now() {
    return DateTime(std::chrono::system_clock::now());
}

std::optional<DateTime> DateTime::parse_iso8601(std::string_view s) {
    // Accept "YYYY-MM-DDTHH:MM:SS" with optional fraction/offset suffix.
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, sec = 0;
    const std::string str(s);
    if (std::sscanf(str.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &sec) != 6) {
        return std::nullopt;
    }
    std::tm tm{};
    tm.tm_year = y - 1900;
    tm.tm_mon = mo - 1;
    tm.tm_mday = d;
    tm.tm_hour = h;
    tm.tm_min = mi;
    tm.tm_sec = sec;
    // The API already reports KST; treat the parsed fields as the UTC-equivalent
    // instant for MVP storage (offset-exact handling is a later refinement).
    const std::time_t t = timegm(&tm);
    return DateTime(std::chrono::system_clock::from_time_t(t));
}

std::string DateTime::to_iso8601() const {
    const std::time_t t = std::chrono::system_clock::to_time_t(tp_);
    std::tm tm{};
    gmtime_r(&t, &tm);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

std::string DateTime::hms_kst() const {
    const std::time_t t = std::chrono::system_clock::to_time_t(tp_) + 9 * 3600;
    std::tm tm{};
    gmtime_r(&t, &tm);
    char buf[16];
    std::strftime(buf, sizeof buf, "%H:%M:%S", &tm);
    return buf;
}

}  // namespace toss
