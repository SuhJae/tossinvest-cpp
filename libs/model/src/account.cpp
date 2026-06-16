#include "toss/model/account.hpp"

#include <nlohmann/json.hpp>

namespace toss {

void from_json(const nlohmann::json& j, Account& v) {
    v.account_no = j.value("accountNo", std::string{});
    v.account_seq = j.value("accountSeq", std::int64_t{0});
    v.account_type = j.value("accountType", std::string{});
}

}  // namespace toss
