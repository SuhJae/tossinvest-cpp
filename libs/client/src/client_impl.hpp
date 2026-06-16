#pragma once
// NON-INSTALLED internal header. Defines TossClient::Impl so that endpoint
// methods can be split across multiple .cpp files (client.cpp, client_market.cpp,
// client_account.cpp, client_orders.cpp). Do NOT include from public headers.

#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <cpr/cpr.h>
#include <nlohmann/json.hpp>

#include "toss/client/client.hpp"
#include "toss/client/rate_limiter.hpp"

namespace toss {

namespace detail {

inline std::int64_t now_unix() {
    using namespace std::chrono;
    return duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

inline std::string join_csv(const std::vector<std::string>& xs) {
    std::string out;
    for (std::size_t i = 0; i < xs.size(); ++i) {
        if (i != 0) out += ',';
        out += xs[i];
    }
    return out;
}

}  // namespace detail

struct TossClient::Impl {
    Credentials creds;
    ClientConfig config;
    TokenBucket bucket;

    std::mutex token_mtx;
    std::string access_token;
    std::int64_t expires_at_unix = 0;

    Impl(Credentials c, ClientConfig cfg)
        : creds(std::move(c)), config(std::move(cfg)), bucket(config.rate_per_sec, config.rate_burst) {}

    // Return a valid bearer token, refreshing via client-credentials if stale.
    Result<std::string> token() {
        std::lock_guard<std::mutex> lk(token_mtx);
        if (!access_token.empty() && expires_at_unix - config.token_skew_s > detail::now_unix()) {
            return access_token;
        }
        const std::string url = config.base_url + "/oauth2/token";
        cpr::Response r = cpr::Post(
            cpr::Url{url},
            cpr::Payload{{"grant_type", "client_credentials"},
                         {"client_id", creds.client_id},
                         {"client_secret", creds.client_secret}});
        if (r.error.code != cpr::ErrorCode::OK) {
            return make_error(ErrorKind::Network, "token request: " + r.error.message);
        }
        if (r.status_code < 200 || r.status_code >= 300) {
            return make_error(ErrorKind::Auth,
                              "token http " + std::to_string(r.status_code) + ": " + r.text);
        }
        try {
            const auto j = nlohmann::json::parse(r.text);
            access_token = j.at("access_token").get<std::string>();
            expires_at_unix = detail::now_unix() + j.value("expires_in", std::int64_t{3600});
        } catch (const std::exception& e) {
            return make_error(ErrorKind::Auth, std::string("token decode: ") + e.what());
        }
        return access_token;
    }

    // Build the standard auth header, optionally adding the account scope header.
    cpr::Header auth_header(const std::string& tok, std::optional<std::int64_t> account_seq) {
        cpr::Header h{{"Authorization", "Bearer " + tok}};
        if (account_seq) h["X-Tossinvest-Account"] = std::to_string(*account_seq);
        return h;
    }

    // Unwrap the {result} / {error} envelope from an HTTP response.
    Result<nlohmann::json> unwrap(const std::string& path, const cpr::Response& r) {
        if (r.error.code != cpr::ErrorCode::OK) {
            return make_error(ErrorKind::Network, path + ": " + r.error.message);
        }
        nlohmann::json body;
        try {
            body = nlohmann::json::parse(r.text);
        } catch (const std::exception& e) {
            return make_error(ErrorKind::Decode, std::string(path) + ": " + e.what());
        }
        if (r.status_code >= 200 && r.status_code < 300) {
            if (!body.contains("result")) {
                return make_error(ErrorKind::Decode, path + ": missing 'result' envelope");
            }
            return body.at("result");
        }
        std::string msg = "http " + std::to_string(r.status_code);
        if (body.contains("error") && body.at("error").contains("message")) {
            msg = body.at("error").at("message").get<std::string>();
        }
        return make_error(ErrorKind::Api, path + ": " + msg);
    }

    // Authenticated GET → unwrapped `result`. When account_seq is set, sends the
    // X-Tossinvest-Account header (account-scoped endpoints).
    Result<nlohmann::json> get_result(const std::string& path, const cpr::Parameters& params,
                                      std::optional<std::int64_t> account_seq = std::nullopt) {
        auto tok = token();
        if (!tok) return std::unexpected(tok.error());
        bucket.acquire();
        cpr::Response r = cpr::Get(cpr::Url{config.base_url + path}, params,
                                   auth_header(*tok, account_seq));
        return unwrap(path, r);
    }

    // Authenticated POST of a JSON body (Content-Type application/json) → unwrapped
    // `result`. When account_seq is set, sends the X-Tossinvest-Account header.
    // An empty body string sends no body (e.g. cancel_order).
    Result<nlohmann::json> post_result(const std::string& path, const std::string& json_body,
                                       std::optional<std::int64_t> account_seq = std::nullopt) {
        auto tok = token();
        if (!tok) return std::unexpected(tok.error());
        bucket.acquire();
        cpr::Header h = auth_header(*tok, account_seq);
        h["Content-Type"] = "application/json";
        cpr::Response r = cpr::Post(cpr::Url{config.base_url + path}, h, cpr::Body{json_body});
        return unwrap(path, r);
    }
};

namespace detail {

// Decode the `result` JSON into T, mapping decode failures to toss::Error.
template <class T>
Result<T> decode(Result<nlohmann::json> r, const char* what) {
    if (!r) return std::unexpected(r.error());
    try {
        return r->get<T>();
    } catch (const std::exception& e) {
        return make_error(ErrorKind::Decode, std::string(what) + ": " + e.what());
    }
}

}  // namespace detail

}  // namespace toss
