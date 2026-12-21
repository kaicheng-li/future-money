#pragma once

#include "model.h"

#include <algorithm>
#include <vector>
#include <stdexcept>

struct DataCoverage {
    std::string message;
    bool limited = false;
    std::string source;
};

inline std::string candle_date_key(std::string value) {
    value.erase(std::remove(value.begin(), value.end(), '-'), value.end());
    return value.substr(0, 8);
}

// Inspect sorted observations before date filtering, keeping the provider's
// actual bounds available even when the requested interval has no overlap.
inline DataCoverage describe_data_coverage(const std::vector<Candle>& rows, const Query& query) {
    if (rows.empty()) throw std::runtime_error("数据源没有返回可用行情");
    const auto first = std::find_if(rows.begin(), rows.end(), [&](const Candle& row) {
        return candle_date_key(row.date) >= query.start_date;
    });
    const auto after = std::find_if(first, rows.end(), [&](const Candle& row) {
        return candle_date_key(row.date) > query.end_date;
    });
    if (first == after) {
        throw std::runtime_error("所选时间区间没有可用行情。数据源本次返回范围：" + rows.front().date + " 至 " + rows.back().date);
    }
    const auto& last = *(after - 1);
    DataCoverage coverage;
    coverage.limited = candle_date_key(rows.front().date) > query.start_date ||
                       candle_date_key(rows.back().date) < query.end_date;
    coverage.message = "请求区间：" + query.start_date + " 至 " + query.end_date +
        "\r\n实际取得的区间内行情：" + first->date + " 至 " + last.date;
    if (coverage.limited) coverage.message += "\r\n时间范围提示：返回数据的首尾未覆盖所选日期，已按可用行情继续回测（休市日也可能造成首尾日期差异）。";
    return coverage;
}
