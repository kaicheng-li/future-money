#include "member_client.h"

#include <windows.h>
#include <winhttp.h>

#include <cstdlib>
#include <ctime>
#include <stdexcept>

// 服务器地址:优先读环境变量 ARBITRAGE_SERVER,否则用编译期默认值。
#ifndef MEMBER_SERVER_URL
#define MEMBER_SERVER_URL "http://www.futuretool.site"
#endif

namespace {
std::wstring widen(const std::string& value) {
    if (value.empty()) return {};
    const int count = MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, nullptr, 0);
    std::wstring result(static_cast<std::size_t>(count), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, result.data(), count);
    result.resize(static_cast<std::size_t>(count - 1));
    return result;
}

std::string json_escape(const std::string& value) {
    std::string out; out.reserve(value.size() + 2);
    for (unsigned char c : value) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) { char buf[8]; sprintf_s(buf, "\\u%04x", c); out += buf; }
            else out += static_cast<char>(c);
        }
    }
    return out;
}

std::string quoted(const std::string& value) { return "\"" + json_escape(value) + "\""; }

// 用机器 GUID 作为设备标识(同一台电脑稳定不变),服务端用它限制同时登录的设备数、识别邀请作弊。
std::string machine_device_id() {
    char value[128]{}; DWORD size = sizeof(value);
    if (RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", "MachineGuid",
                     RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, value, &size) == ERROR_SUCCESS && value[0])
        return std::string("win-") + value;
    char name[MAX_COMPUTERNAME_LENGTH + 1]{}; DWORD n = sizeof(name);
    GetComputerNameA(name, &n);
    return std::string("host-") + name;
}

const Json* find(const Json& object, const char* key) {
    if (!object.is_object()) return nullptr;
    const auto& map = object.as_object(); const auto it = map.find(key);
    return it == map.end() ? nullptr : &it->second;
}
std::string str_of(const Json& object, const char* key) {
    const Json* v = find(object, key); return v && v->is_string() ? v->as_string() : std::string();
}
double num_of(const Json& object, const char* key) {
    const Json* v = find(object, key); return v && v->is_number() ? v->as_number() : 0.0;
}
}  // namespace

MemberClient::MemberClient() : device_id_(machine_device_id()) {
    const char* env = std::getenv("ARBITRAGE_SERVER");
    base_url_ = env && *env ? env : MEMBER_SERVER_URL;
    while (!base_url_.empty() && base_url_.back() == '/') base_url_.pop_back();
}

ApiResult MemberClient::call(const std::string& method, const std::string& path, const std::string& body) const {
    ApiResult result;
    HINTERNET session = nullptr, connect = nullptr, request = nullptr;
    auto cleanup = [&] {
        if (request) WinHttpCloseHandle(request);
        if (connect) WinHttpCloseHandle(connect);
        if (session) WinHttpCloseHandle(session);
    };
    auto network_failure = [&](const char* text) {
        cleanup(); result.network_error = true;
        result.message = std::string("无法连接会员服务器(") + text + "),请检查网络后重试。"; return result;
    };

    URL_COMPONENTS parts{}; parts.dwStructSize = sizeof(parts);
    wchar_t host[256]{}; wchar_t url_path[2048]{}; wchar_t extra[1024]{};
    parts.lpszHostName = host; parts.dwHostNameLength = 255;
    parts.lpszUrlPath = url_path; parts.dwUrlPathLength = 2047;
    parts.lpszExtraInfo = extra; parts.dwExtraInfoLength = 1023;
    const std::wstring url = widen(base_url_ + path);
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts)) return network_failure("服务器地址无效");

    session = WinHttpOpen(L"ArbitrageTool/2.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    if (!session) return network_failure("WinHttpOpen");
    WinHttpSetTimeouts(session, 5000, 8000, 10000, 15000);
    connect = WinHttpConnect(session, host, parts.nPort, 0);
    if (!connect) return network_failure("连接失败");
    const std::wstring target = std::wstring(url_path) + extra;
    request = WinHttpOpenRequest(connect, widen(method).c_str(), target.c_str(), nullptr, WINHTTP_NO_REFERER,
                                 WINHTTP_DEFAULT_ACCEPT_TYPES, parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if (!request) return network_failure("请求失败");

    std::wstring headers = L"Content-Type: application/json\r\n";
    if (!token_.empty()) headers += L"Authorization: Bearer " + widen(token_) + L"\r\n";
    const DWORD length = static_cast<DWORD>(body.size());
    BOOL ok = WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(-1L),
                                 body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data()), length, length, 0);
    if (ok) ok = WinHttpReceiveResponse(request, nullptr);
    if (!ok) return network_failure("超时或服务器无响应");

    DWORD status = 0, status_size = sizeof(status);
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size, WINHTTP_NO_HEADER_INDEX);
    result.http_status = static_cast<int>(status);

    std::string text;
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request, &available) || !available) break;
        std::string chunk(available, '\0'); DWORD read = 0;
        if (!WinHttpReadData(request, chunk.data(), available, &read) || !read) break;
        text.append(chunk.data(), read);
        if (text.size() > 4 * 1024 * 1024) break;
    }
    cleanup();

    try {
        result.data = Json::parse(text);
        const Json* ok_value = find(result.data, "ok");
        result.ok = status == 200 && ok_value != nullptr && ok_value->is_bool() && ok_value->as_bool();
        if (!result.ok) {
            result.code = str_of(result.data, "code");
            result.message = str_of(result.data, "message");
            if (result.message.empty()) result.message = "服务器返回了错误(HTTP " + std::to_string(status) + ")";
        }
    } catch (const std::exception&) {
        result.network_error = true;
        result.message = "服务器响应格式异常(HTTP " + std::to_string(status) + "),请确认服务器地址正确。";
    }
    return result;
}

ApiResult MemberClient::send_code(const std::string& phone, const std::string& purpose) const {
    return call("POST", "/auth/sms/send", "{\"phone\":" + quoted(phone) + ",\"purpose\":" + quoted(purpose) + "}");
}

ApiResult MemberClient::register_user(const std::string& phone, const std::string& code, const std::string& password, const std::string& invite_code) const {
    return call("POST", "/auth/register", "{\"phone\":" + quoted(phone) + ",\"code\":" + quoted(code) + ",\"password\":" + quoted(password) +
                ",\"invite_code\":" + quoted(invite_code) + ",\"device_id\":" + quoted(device_id_) + "}");
}

ApiResult MemberClient::login(const std::string& phone, const std::string& password) const {
    return call("POST", "/auth/login", "{\"phone\":" + quoted(phone) + ",\"password\":" + quoted(password) + ",\"device_id\":" + quoted(device_id_) + "}");
}

ApiResult MemberClient::me() const { return call("GET", "/me", ""); }
ApiResult MemberClient::reserve() const { return call("POST", "/quota/reserve", "{}"); }
ApiResult MemberClient::finish(const std::string& run_token, bool commit) const {
    return call("POST", commit ? "/quota/commit" : "/quota/refund", "{\"run_token\":" + quoted(run_token) + "}");
}

MemberInfo MemberClient::parse_info(const ApiResult& result) {
    MemberInfo info;
    if (!result.ok) return info;
    const Json& d = result.data;
    info.phone = str_of(d, "phone"); info.invite_code = str_of(d, "invite_code"); info.payment_hint = str_of(d, "payment_hint");
    info.remaining = static_cast<int>(num_of(d, "remaining"));
    info.invited_count = static_cast<int>(num_of(d, "invited_count"));
    info.reward_per_invite = static_cast<int>(num_of(d, "reward_per_invite"));
    info.price = num_of(d, "price");
    info.plan_quota = static_cast<int>(num_of(d, "plan_quota"));
    info.member_expires_at = num_of(d, "member_expires_at");     // null → 0
    info.earliest_expiry = num_of(d, "earliest_expiry");
    info.is_admin = str_of(d, "role") == "admin";
    info.valid = true;
    return info;
}

std::string MemberClient::format_date(double epoch_seconds) {
    if (epoch_seconds <= 0) return "--";
    const std::time_t t = static_cast<std::time_t>(epoch_seconds);
    std::tm local{}; localtime_s(&local, &t);
    char buf[32]; std::strftime(buf, sizeof(buf), "%Y-%m-%d", &local);
    return buf;
}
