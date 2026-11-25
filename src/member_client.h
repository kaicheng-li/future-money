#pragma once

#include "json.h"

#include <string>
#include <vector>

// 会员服务 API 的客户端封装。所有额度/会员判断都在服务端,这里只负责发请求、解析结果。
struct ApiResult {
    bool ok = false;               // 服务端返回 ok=true
    bool network_error = false;    // 网络不通 / 服务端不可达
    int http_status = 0;
    std::string code;              // 服务端错误码,如 no_quota / bad_code / device_limit
    std::string message;           // 可直接展示给用户的中文提示
    Json data;                     // 完整响应
};

struct MemberInfo {
    std::string phone, invite_code, payment_hint;
    int remaining = 0;
    int plan_quota = 100;
    int invited_count = 0;
    int reward_per_invite = 5;
    double price = 500;
    double member_expires_at = 0;  // 0 = 非会员
    double earliest_expiry = 0;    // 最早到期的有效额度包,0 = 无
    bool is_admin = false;
    bool valid = false;
};

class MemberClient {
public:
    MemberClient();

    void set_token(std::string token) { token_ = std::move(token); }
    const std::string& token() const { return token_; }
    const std::string& device_id() const { return device_id_; }
    const std::string& base_url() const { return base_url_; }

    ApiResult send_code(const std::string& phone, const std::string& purpose) const;
    ApiResult register_user(const std::string& phone, const std::string& code, const std::string& password, const std::string& invite_code) const;
    ApiResult login(const std::string& phone, const std::string& password) const;
    ApiResult me() const;
    ApiResult reserve() const;
    ApiResult finish(const std::string& run_token, bool commit) const;

    static MemberInfo parse_info(const ApiResult& result);
    static std::string format_date(double epoch_seconds);

private:
    std::string base_url_;
    std::string token_;
    std::string device_id_;

    ApiResult call(const std::string& method, const std::string& path, const std::string& body) const;
};
