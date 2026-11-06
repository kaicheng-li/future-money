#include "official_exchange.h"

#include "json.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <cctype>
#include <ctime>
#include <iomanip>
#include <map>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <atomic>
#include <future>
#include <mutex>
#include <thread>

namespace {
struct RawCandle { std::string contract; Candle candle; };

std::wstring wide(const std::string& value) { return std::wstring(value.begin(), value.end()); }

std::string http_request(const std::wstring& url, const std::string& body = {}) {
    URL_COMPONENTS parts{}; parts.dwStructSize = sizeof(parts);
    wchar_t host[256]{}, path[4096]{}, extra[4096]{};
    parts.lpszHostName = host; parts.dwHostNameLength = 255;
    parts.lpszUrlPath = path; parts.dwUrlPathLength = 4095;
    parts.lpszExtraInfo = extra; parts.dwExtraInfoLength = 4095;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts)) throw std::runtime_error("官方行情地址无效");
    HINTERNET session = WinHttpOpen(L"ArbitrageTool/official-exchange", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    if (!session) throw std::runtime_error("无法创建官方行情连接");
    WinHttpSetTimeouts(session, 5000, 5000, 8000, 8000);
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
    WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
    HINTERNET connect = WinHttpConnect(session, host, parts.nPort, 0);
    std::wstring target = std::wstring(path) + extra;
    HINTERNET request = connect ? WinHttpOpenRequest(connect, body.empty() ? L"GET" : L"POST", target.c_str(), nullptr, nullptr, nullptr,
        parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : nullptr;
    if (!request) { if (connect) WinHttpCloseHandle(connect); WinHttpCloseHandle(session); throw std::runtime_error("无法打开官方行情请求"); }
    const wchar_t* headers = body.empty()
        ? L"User-Agent: ArbitrageTool/1.0\r\nAccept: */*\r\n"
        : L"User-Agent: ArbitrageTool/1.0\r\nContent-Type: application/x-www-form-urlencoded; charset=UTF-8\r\nAccept: application/json, text/plain, */*\r\n";
    BOOL ok = body.empty()
        ? WinHttpSendRequest(request, headers, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
        : WinHttpSendRequest(request, headers, static_cast<DWORD>(-1), const_cast<char*>(body.data()), static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0);
    DWORD winhttp_error = ok ? ERROR_SUCCESS : GetLastError();
    if (ok) {
        ok = WinHttpReceiveResponse(request, nullptr);
        if (!ok) winhttp_error = GetLastError();
    }
    DWORD status = 0, status_size = sizeof(status);
    if (ok) WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &status_size, nullptr);
    std::string result;
    if (ok && status >= 200 && status < 300) {
        DWORD available = 0;
        while (WinHttpQueryDataAvailable(request, &available) && available != 0) {
            std::string chunk(available, '\0'); DWORD read = 0;
            if (!WinHttpReadData(request, chunk.data(), available, &read)) break;
            result.append(chunk.data(), read);
        }
    }
    WinHttpCloseHandle(request); WinHttpCloseHandle(connect); WinHttpCloseHandle(session);
    if (!ok || status < 200 || status >= 300) {
        throw std::runtime_error("官方行情接口返回 HTTP " + std::to_string(status) + "，WinHTTP错误 " + std::to_string(winhttp_error));
    }
    if (result.empty()) throw std::runtime_error("官方行情接口返回空数据");
    return result;
}

double number(const Json& value) {
    if (value.is_number()) return value.as_number();
    if (value.is_string()) { try { return std::stod(value.as_string()); } catch (...) {} }
    return 0;
}

double number_text(std::string value) {
    value.erase(std::remove(value.begin(), value.end(), ','), value.end());
    if (value.empty() || value == "-" || value == "--") return 0;
    try { return std::stod(value); } catch (...) { return 0; }
}

std::string text(const Json& value) {
    return value.is_string() ? value.as_string() : (value.is_number() ? std::to_string(value.as_number()) : "");
}

std::string trim(std::string value) {
    value.erase(std::remove_if(value.begin(), value.end(), [](unsigned char c) { return std::isspace(c) != 0; }), value.end());
    return value;
}

std::string upper(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return value;
}

std::string date_add(const std::string& date, int days) {
    std::tm tm{}; std::istringstream in(date); in >> std::get_time(&tm, "%Y%m%d");
    if (in.fail()) throw std::runtime_error("日期格式应为 YYYYMMDD");
    tm.tm_hour = 12;
    const std::time_t timestamp = std::mktime(&tm) + static_cast<std::time_t>(days) * 24 * 60 * 60;
    tm = *std::localtime(&timestamp);
    std::ostringstream out; out << std::put_time(&tm, "%Y%m%d"); return out.str();
}

std::string date_before(const std::string& date) { return date_add(date, -100); }

std::string exchange(const Query& query) {
    const auto dot = query.main_code.find_last_of('.');
    if (dot != std::string::npos) return upper(query.main_code.substr(dot + 1));
    if (query.exchange == "上期所") return "SHFE";
    if (query.exchange == "上期能源") return "INE";
    if (query.exchange == "大商所") return "DCE";
    if (query.exchange == "郑商所") return "CZCE";
    if (query.exchange == "中金所") return "CFFEX";
    if (query.exchange == "广期所") return "GFEX";
    return upper(query.exchange);
}

std::string requested_product(const Query& query) {
    std::string value = query.main_code.empty() ? query.contract_code : query.main_code;
    const auto dot = value.find_last_of('.'); if (dot != std::string::npos) value.resize(dot);
    value = upper(value);
    if (!query.main_code.empty() && !query.contract_code.empty()) {
        std::string contract = upper(query.contract_code);
        const auto contract_dot = contract.find_last_of('.'); if (contract_dot != std::string::npos) contract.resize(contract_dot);
        if (std::all_of(contract.begin(), contract.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) value += contract;
        else if (contract.find_first_of("0123456789") != std::string::npos && contract.rfind(value, 0) == 0) value = contract;
    }
    return value;
}

bool contract_matches(const std::string& contract, const std::string& requested) {
    const std::string actual = upper(trim(contract));
    const std::string wanted = upper(trim(requested));
    if (wanted.empty()) return true;
    const bool concrete = std::any_of(wanted.begin(), wanted.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
    return concrete ? actual == wanted : actual.rfind(wanted, 0) == 0;
}

std::string object_text(const Json::object& object, std::initializer_list<const char*> keys) {
    for (const char* key : keys) { const auto it = object.find(key); if (it != object.end()) return text(it->second); }
    return {};
}

double object_number(const Json::object& object, std::initializer_list<const char*> keys) {
    for (const char* key : keys) { const auto it = object.find(key); if (it != object.end()) return number(it->second); }
    return 0;
}

std::vector<RawCandle> parse_shfe(const std::string& response, const std::string& date) {
    const auto start = response.find('{'); const auto end = response.rfind('}');
    if (start == std::string::npos || end <= start) throw std::runtime_error("交易所 JSON 格式无法识别");
    const Json root = Json::parse(response.substr(start, end - start + 1));
    const Json* records = nullptr;
    try { records = &root.at("o_curinstrument"); }
    catch (...) {
        try { records = &root.at("o_cursor"); }
        catch (...) { records = &root.at("data"); }
    }
    std::vector<RawCandle> result;
    for (const auto& item : records->as_array()) {
        if (!item.is_object()) continue;
        const auto& object = item.as_object();
        RawCandle row;
        row.contract = object_text(object, {"INSTRUMENTID", "instrumentid"});
        if (row.contract.empty()) {
            const std::string product = object_text(object, {"PRODUCTGROUPID", "PRODUCTID", "productid"});
            const std::string delivery = object_text(object, {"DELIVERYMONTH", "deliverymonth"});
            row.contract = product + delivery;
        }
        row.candle.date = date;
        row.candle.open = object_number(object, {"OPENPRICE", "open"});
        row.candle.high = object_number(object, {"HIGHESTPRICE", "high"});
        row.candle.low = object_number(object, {"LOWESTPRICE", "low"});
        row.candle.close = object_number(object, {"CLOSEPRICE", "close"});
        row.candle.settle = object_number(object, {"SETTLEMENTPRICE", "settle"});
        row.candle.volume = object_number(object, {"VOLUME", "volume"});
        row.candle.open_interest = object_number(object, {"OPENINTEREST", "open_interest"});
        if (!row.contract.empty()) result.push_back(std::move(row));
    }
    return result;
}

std::vector<RawCandle> parse_pipe_file(const std::string& response, const std::string& date, const std::string& requested) {
    std::vector<RawCandle> result;
    std::istringstream input(response); std::string line;
    while (std::getline(input, line)) {
        if (line.find('|') == std::string::npos) continue;
        std::vector<std::string> cells; std::string cell;
        for (char c : line) { if (c == '|') { cells.push_back(trim(cell)); cell.clear(); } else cell += c; }
        cells.push_back(trim(cell));
        if (cells.size() < 8 || !contract_matches(cells[0], requested)) continue;
        RawCandle row; row.contract = cells[0]; row.candle.date = date;
        row.candle.open = number_text(cells[2]); row.candle.high = number_text(cells[3]); row.candle.low = number_text(cells[4]); row.candle.close = number_text(cells[5]); row.candle.settle = number_text(cells[6]);
        if (cells.size() > 9) row.candle.volume = number_text(cells[9]);
        if (cells.size() > 10) row.candle.open_interest = number_text(cells[10]);
        result.push_back(std::move(row));
    }
    return result;
}

std::vector<RawCandle> fetch_day(const std::string& market, const std::string& date, const std::string& requested) {
    if (market == "SHFE" || market == "INE") {
        const std::string host = market == "INE" ? "https://www.ine.cn/data/tradedata/future/dailydata/kx" : "https://www.shfe.com.cn/data/tradedata/future/dailydata/kx";
        return parse_shfe(http_request(wide(host + date + ".dat")), date);
    }
    if (market == "CZCE") {
        const std::string url = "http://www.czce.com.cn/cn/DFSStaticFiles/Future/" + date.substr(0, 4) + "/" + date + "/FutureDataDaily.txt";
        return parse_pipe_file(http_request(wide(url)), date, requested);
    }
    if (market == "GFEX") {
        const std::string body = "trade_date=" + date + "&trade_type=0";
        const std::string response = http_request(L"http://www.gfex.com.cn/u/interfacesWebTiDayQuotes/loadList", body);
        const Json root = Json::parse(response);
        const auto& records = root.at("data").as_array();
        std::vector<RawCandle> result;
        for (const auto& item : records) {
            if (!item.is_object()) continue;
            const auto& object = item.as_object();
            RawCandle row;
            row.contract = object_text(object, {"varietyOrder"}) + object_text(object, {"delivMonth"});
            if (!contract_matches(row.contract, requested)) continue;
            row.candle.date = date;
            row.candle.open = object_number(object, {"open"}); row.candle.high = object_number(object, {"high"}); row.candle.low = object_number(object, {"low"}); row.candle.close = object_number(object, {"close"});
            row.candle.volume = object_number(object, {"volumn", "volume"}); row.candle.open_interest = object_number(object, {"openInterest"}); row.candle.settle = object_number(object, {"clearPrice"});
            if (!row.contract.empty()) result.push_back(std::move(row));
        }
        return result;
    }
    if (market == "DCE") throw std::runtime_error("DCE 官方日行情目前以 Excel 导出格式提供，需接入 Excel/ZIP 解析器后启用");
    if (market == "CFFEX") throw std::runtime_error("CFFEX 官方历史日行情目前以 ZIP/GBK 文件提供，需接入 ZIP 解析器后启用");
    throw std::runtime_error("暂不支持该交易所官方日行情：" + market);
}

std::vector<Candle> select_contract(std::vector<RawCandle> rows, const std::string& requested) {
    const bool concrete = std::any_of(requested.begin(), requested.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
    std::map<std::string, RawCandle> daily;
    for (auto& row : rows) {
        if (!contract_matches(row.contract, requested)) continue;
        auto it = daily.find(row.candle.date);
        if (it == daily.end() || concrete || row.candle.open_interest > it->second.candle.open_interest ||
            (row.candle.open_interest == it->second.candle.open_interest && row.candle.volume > it->second.candle.volume)) daily[row.candle.date] = std::move(row);
    }
    std::vector<Candle> result; for (auto& [date, row] : daily) result.push_back(std::move(row.candle));
    return result;
}
}

std::vector<Candle> OfficialExchangeProvider::fetch(const Query& query) const {
    if (query.start_date.empty() || query.end_date.empty()) throw std::runtime_error("请填写起止日期");
    const std::string market = exchange(query);
    const std::string requested = requested_product(query);
    if (requested.empty()) throw std::runtime_error("请填写主连代码或期货代码");

    std::vector<std::string> dates;
    for (std::string date = date_before(query.start_date); date <= query.end_date; date = date_add(date, 1)) {
        std::tm tm{}; std::istringstream in(date); in >> std::get_time(&tm, "%Y%m%d");
        if (in) {
            tm.tm_hour = 12;
            std::mktime(&tm);
            if (tm.tm_wday != 0 && tm.tm_wday != 6) dates.push_back(date);
        }
        if (date == query.end_date) break;
    }

    std::vector<RawCandle> rows;
    std::mutex rows_mutex;
    std::atomic<std::size_t> next{0};
    std::exception_ptr fatal_error;
    std::atomic<std::size_t> successful_days{0};
    std::atomic<std::size_t> failed_days{0};
    std::atomic<unsigned> network_failures{0};
    std::string first_error;
    std::mutex error_mutex;
    const unsigned worker_count = std::min<unsigned>(6, std::max<unsigned>(1, std::thread::hardware_concurrency()));
    std::vector<std::future<void>> workers;
    for (unsigned worker = 0; worker < worker_count; ++worker) {
        workers.push_back(std::async(std::launch::async, [&] {
            while (true) {
                if (network_failures.load() >= 3) return;
                const std::size_t index = next.fetch_add(1);
                if (index >= dates.size()) return;
                try {
                    auto day = fetch_day(market, dates[index], requested);
                    ++successful_days;
                    std::lock_guard<std::mutex> lock(rows_mutex);
                    rows.insert(rows.end(), day.begin(), day.end());
                } catch (const std::runtime_error& error) {
                    ++failed_days;
                    const std::string message = error.what();
                    if (message.find("HTTP 0") != std::string::npos) ++network_failures;
                    {
                        std::lock_guard<std::mutex> lock(error_mutex);
                        if (first_error.empty()) first_error = error.what();
                    }
                    if (message.find("需接入") != std::string::npos) {
                        std::lock_guard<std::mutex> lock(error_mutex);
                        if (!fatal_error) fatal_error = std::current_exception();
                        return;
                    }
                }
            }
        }));
    }
    for (auto& worker : workers) worker.get();
    if (fatal_error) std::rethrow_exception(fatal_error);
    auto result = select_contract(std::move(rows), requested);
    if (result.empty()) {
        if (!first_error.empty() && successful_days == 0) throw std::runtime_error("官方行情请求失败：" + first_error);
        throw std::runtime_error("官方交易所未返回该合约的历史日线；请检查交易所、品种代码和日期范围");
    }
    return result;
}
