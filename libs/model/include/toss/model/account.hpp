#pragma once
#include <cstdint>
#include <string>

#include <nlohmann/json_fwd.hpp>

namespace toss {

/// One brokerage account belonging to the authenticated user.
struct Account {
    std::string account_no;        ///< human-facing account number
    std::int64_t account_seq = 0;  ///< stable id used to scope account endpoints
    std::string account_type;      ///< e.g. "STOCK" (kept as string for now)
};

void from_json(const nlohmann::json& j, Account& v);

}  // namespace toss
