#include "legacy_strategy.h"
#include "data_coverage.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cmath>
#include <stdexcept>

namespace {
double round2(double value) { return std::nearbyint(value * 100) / 100; }
double next_ema(double previous, double value, int span) {
    return previous + 2.0 / (span + 1) * (value - previous);
}
// Python 3.9 float(str) 的接受规则：去掉首尾空白；全角数字按数字处理；
// 数字之间允许单个下划线；支持 inf/infinity/nan；不接受十六进制。
// 原程序在 float() 失败时抛出 ValueError，这里同样抛出异常。
double number(const std::string& raw) {
    std::string text;
    for (size_t i = 0; i < raw.size(); ++i) {
        const unsigned char c = raw[i];
        if (c == 0xEF && i + 2 < raw.size() && static_cast<unsigned char>(raw[i + 1]) == 0xBC &&
            static_cast<unsigned char>(raw[i + 2]) >= 0x90 && static_cast<unsigned char>(raw[i + 2]) <= 0x99) {
            text += static_cast<char>('0' + static_cast<unsigned char>(raw[i + 2]) - 0x90);  // ０-９
            i += 2;
        } else if (c == 0xE3 && i + 2 < raw.size() && static_cast<unsigned char>(raw[i + 1]) == 0x80 &&
                   static_cast<unsigned char>(raw[i + 2]) == 0x80) {
            text += ' ';  // 全角空格
            i += 2;
        } else text += static_cast<char>(c);
    }
    const auto first = text.find_first_not_of(" \t\r\n\v\f");
    if (first == std::string::npos) throw std::runtime_error("指标输入“" + raw + "”无法转成数字（原程序 float() 在此同样报错）");
    text = text.substr(first, text.find_last_not_of(" \t\r\n\v\f") - first + 1);
    std::string lower;
    for (char c : text) lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const std::string body = (lower[0] == '+' || lower[0] == '-') ? lower.substr(1) : lower;
    const double sign = lower[0] == '-' ? -1.0 : 1.0;
    if (body == "inf" || body == "infinity") return sign * HUGE_VAL;
    if (body == "nan") return std::nan("");
    // [digits][.digits][e[+-]digits]，digits = 数字(可用单个 _ 分隔)
    std::string clean;
    size_t i = 0, mantissa_digits = 0;
    const auto digits = [&](size_t& count) {
        size_t n = 0;
        while (i < body.size()) {
            if (std::isdigit(static_cast<unsigned char>(body[i]))) { clean += body[i++]; ++n; }
            else if (body[i] == '_' && n && i + 1 < body.size() && std::isdigit(static_cast<unsigned char>(body[i + 1]))) ++i;
            else break;
        }
        count += n;
        return n;
    };
    digits(mantissa_digits);
    if (i < body.size() && body[i] == '.') { clean += body[i++]; digits(mantissa_digits); }
    bool ok = mantissa_digits > 0;
    if (ok && i < body.size() && body[i] == 'e') {
        clean += body[i++];
        if (i < body.size() && (body[i] == '+' || body[i] == '-')) clean += body[i++];
        size_t exponent_digits = 0;
        ok = digits(exponent_digits) > 0;
    }
    if (!ok || i != body.size()) throw std::runtime_error("指标输入“" + raw + "”无法转成数字（原程序 float() 在此同样报错）");
    return sign * std::strtod(clean.c_str(), nullptr);
}

void indicators(std::vector<Candle>& rows, StrategyMode mode) {
    double fast = rows.front().close, slow = fast, dea = 0;
    for (size_t i = 0; i < rows.size(); ++i) {
        auto& row = rows[i];
        row.buy = row.sell = row.profit = 0;
        row.buy_empty = row.sell_empty = row.profit_empty = true;
        row.state = 0;
        if (mode == StrategyMode::Bollinger) {
            if (i + 1 < 26) { row.mid = row.top = row.bottom = 0; continue; }
            double sum = 0, squared = 0;
            for (size_t j = i + 1 - 26; j <= i; ++j) sum += rows[j].close;
            row.mid = sum / 26;
            for (size_t j = i + 1 - 26; j <= i; ++j) squared += std::pow(rows[j].close - row.mid, 2);
            const double sd = std::sqrt(squared / 25);
            row.top = row.mid + 2 * sd;
            row.bottom = row.mid - 2 * sd;
        } else {
            if (i) { fast = next_ema(fast, row.close, 12); slow = next_ema(slow, row.close, 26); }
            // Original pandas code rounds each EMA before subtracting them.
            row.diff = round2(fast) - round2(slow);
            dea = i ? next_ema(dea, row.diff, 9) : row.diff;
            row.dea = round2(dea);
            row.macd = 2 * (row.diff - row.dea);
        }
    }
}
}

namespace {
void set_buy(Candle& row, double price) { row.buy = price; row.buy_empty = false; }
void set_sell(Candle& row, double price) { row.sell = price; row.sell_empty = false; }

// BOLL.py strategy()。源码只算总利润；每行 profit 按同一算法记在平仓那一行，合计与总利润一致。
double bollinger(std::vector<Candle>& rows, const std::string& parameter) {
    double total = 0;
    int position = 0;
    if (parameter.empty()) {
        // 交易列表 ('Buy'/'Sell', 价格)，总利润 = 所有卖出价之和 - 所有买入价之和（含未平仓的开仓价）
        double entry = 0;
        for (auto& row : rows) {
            const double c = row.close, top = row.top, bottom = row.bottom, mid = row.mid;
            if (c > top && position == 0) { set_buy(row, top); total -= top; position = 1; entry = top; }
            else if (c < bottom && position == 0) { set_sell(row, bottom); total += bottom; position = -1; entry = bottom; }
            else if (bottom <= c && c <= mid && position == 1) { set_sell(row, mid); total += mid; row.profit = mid - entry; position = 0; }
            else if (top >= c && c >= mid && position == -1) { set_buy(row, mid); total -= mid; row.profit = entry - mid; position = 0; }
            else if (c < bottom && position == 1) { set_sell(row, mid + bottom); total += mid + bottom; row.profit = mid - entry; entry = bottom; position = -1; }
            else if (c > top && position == -1) { set_buy(row, mid + top); total -= mid + top; row.profit = entry - mid; entry = top; position = 1; }
        }
        if (position != 0 && !rows.empty()) {
            rows.back().profit += position > 0 ? -entry : entry;
            rows.back().note = "期末未平仓：原程序把这笔开仓价计入了总盈亏";
        }
        return total;
    }
    const double ratio = number(parameter);
    struct Trade { int direction; double price; size_t row; };
    std::vector<Trade> trades;
    bool is_long = false, is_short = false;
    for (size_t i = 0; i < rows.size(); ++i) {
        auto& row = rows[i];
        const double c = row.close, top = row.top, bottom = row.bottom, mid = row.mid;
        if (c > top) {
            if (position == 0) { trades.push_back({1, top, i}); set_buy(row, top); position = 1; is_long = false; }
            else if (position == 1) {
                if (!is_long) {
                    const double last = trades.back().price;
                    if (c > last * (1 + ratio)) { trades.push_back({1, last * (1 + ratio), i}); set_buy(row, last * (1 + ratio)); row.note = "补一手"; is_long = true; }
                }
            } else if (position == -1) {
                trades.push_back({1, mid, i}); trades.push_back({1, top, i});
                set_buy(row, mid + top); position = 1; is_long = false;
            }
        } else if (c < bottom) {
            if (position == 0) { trades.push_back({-1, bottom, i}); set_sell(row, bottom); position = -1; is_short = false; }
            else if (position == -1) {
                if (!is_short) {
                    const double last = trades.back().price;
                    if (c < last * (1 - ratio)) { trades.push_back({-1, last * (1 - ratio), i}); set_sell(row, last * (1 - ratio)); row.note = "补一手"; is_short = true; }
                }
            } else if (position == 1) {
                trades.push_back({-1, mid, i}); trades.push_back({-1, bottom, i});
                set_sell(row, mid + bottom); position = -1; is_short = false;
            }
        } else if (bottom <= c && c <= mid && position == 1) {
            trades.push_back({-1, mid, i}); set_sell(row, mid); position = 0; is_long = false;
        } else if (top >= c && c >= mid && position == -1) {
            trades.push_back({1, mid, i}); set_buy(row, mid); position = 0; is_short = false;
        }
    }
    // 源码：x=1; split=[-1]; 方向变化时，把 split[-1]+1 .. x-1 这一段按 trades[x] 的价格平仓
    long long x = 1;
    std::vector<long long> split{-1};
    while (x <= static_cast<long long>(trades.size()) - 1) {
        if (trades[x].direction == trades[x - 1].direction) { ++x; continue; }
        for (long long n = split.back() + 1; n < x; ++n) {
            const double gain = trades[x].direction == 1 ? trades[n].price - trades[x].price : trades[x].price - trades[n].price;
            total += gain;
            rows[trades[x].row].profit += gain;
        }
        split.push_back(x);
        ++x;
    }
    return total;
}

// MACD.py strategy()
double macd(std::vector<Candle>& rows, const std::string& parameter) {
    for (auto& row : rows) row.state = row.macd > 0 ? 1 : (row.macd < 0 ? -1 : 0);
    const bool filled = !parameter.empty();
    const double ratio = filled ? number(parameter) : 0;
    const long long count = static_cast<long long>(rows.size());
    // iloc 允许负下标，向前找上一个非零 state 时会绕到末尾，保留这一行为
    const auto state_at = [&](long long index) { return rows[static_cast<size_t>(index < 0 ? index + count : index)].state; };
    std::vector<int> hold_state;
    std::vector<double> hold_code;
    for (long long i = 1; i < count; ++i) {
        auto& row = rows[static_cast<size_t>(i)];
        const auto zero_both = [&] { if (!filled) { set_buy(row, 0); set_sell(row, 0); } };
        if (row.state == 0) { zero_both(); hold_state.push_back(0); hold_code.push_back(filled ? row.close : 0); continue; }
        long long a = 1;
        while (state_at(i - a) == 0) ++a;
        const int previous = state_at(i - a);
        if (row.state == previous) { zero_both(); hold_state.push_back(0); hold_code.push_back(filled ? row.close : 0); }
        else if (row.state == 1 && previous == -1) {
            set_buy(row, row.close); if (!filled) set_sell(row, 0);
            hold_state.push_back(1); hold_code.push_back(row.close);
        } else if (row.state == -1 && previous == 1) {
            if (!filled) set_buy(row, 0);
            set_sell(row, row.close);
            hold_state.push_back(-1); hold_code.push_back(row.close);
        }
    }
    if (filled) {
        bool is_double = false;
        int position = 0;
        std::vector<double> split;
        for (size_t x = 0; x < hold_state.size(); ++x) {
            if (hold_state[x] == 0 && position == 0) continue;
            else if (hold_state[x] == 1) { split.push_back(hold_code[x]); is_double = false; position = 1; }
            else if (hold_state[x] == -1) { split.push_back(hold_code[x]); is_double = false; position = -1; }
            else if (position != 0 && hold_state[x] == 0 && !is_double) {
                if (position == 1 && hold_code[x] >= split.back() * (1 + ratio)) {
                    const double price = split.back() * (1 + ratio);
                    set_buy(rows[x + 1], price); rows[x + 1].note = "补一手";
                    hold_state[x] = 1; hold_code[x] = price; is_double = true;
                } else if (position == -1 && hold_code[x] <= split.back() * (1 - ratio)) {
                    const double price = split.back() * (1 - ratio);
                    set_sell(rows[x + 1], price); rows[x + 1].note = "补一手";
                    hold_state[x] = -1; hold_code[x] = price; is_double = true;
                }
            }
        }
    }
    double total = 0;
    const size_t size = hold_state.size();
    for (size_t i = 0; i < size; ++i) {
        double profit = 0;
        if (hold_state[i] != 0) {
            size_t n = 0;
            for (; n < size - i; ++n) if (hold_state[i] != hold_state[i + n] && hold_state[i + n] != 0) break;
            if (n == size - i) --n;  // Python 的 for 循环结束后 n 停在最后一个值
            if (hold_state[i] != hold_state[i + n] && hold_state[i + n] != 0)
                profit = -(hold_code[i] * hold_state[i] + hold_code[i + n] * hold_state[i + n]);
        }
        rows[i + 1].profit = profit;
        rows[i + 1].profit_empty = false;
        total += profit;
    }
    return total;
}
}

BacktestResult run_legacy_backtest(std::vector<Candle> rows, StrategyMode mode,
    const std::string& parameter, const std::string& provider, const std::string& start_date) {
    if (rows.empty()) throw std::runtime_error("没有获取到行情数据");
    // 源码 data()：先用含预热期的数据算指标，再筛出开始日之后的行，NaN 填 0
    indicators(rows, mode);
    if (!start_date.empty()) rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Candle& row) {
        return candle_date_key(row.date) < start_date;
    }), rows.end());
    if (rows.empty()) throw std::runtime_error("所选区间没有行情数据");
    for (auto& row : rows) { row.buy_empty = row.sell_empty = row.profit_empty = true; row.note.clear(); }
    const double total = mode == StrategyMode::Bollinger ? bollinger(rows, parameter) : macd(rows, parameter);
    if (mode == StrategyMode::Bollinger) for (auto& row : rows) row.profit_empty = false;
    return BacktestResult{std::move(rows), total, provider, mode == StrategyMode::Bollinger ? "按 BOLL.py 源码计算" : "按 MACD.py 源码计算"};
}
