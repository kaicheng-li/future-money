#include "strategy.h"
#include "legacy_strategy.h"
#include "strategy_parameters.h"

#include <cmath>
#include <numeric>
#include <stdexcept>
#include <algorithm>

namespace {
double parse_buffer(const std::string& text) { if (text.empty()) return 0; try { return std::stod(text); } catch (...) { throw std::runtime_error("指标参数必须是数字"); } }
void settle_profit(std::vector<Candle>& rows, double& total) {
    int position = 0; double entry = 0;
    for (auto& c : rows) {
        c.profit = 0;
        if (position == 0) {
            if (c.buy != 0) { position = 1; entry = c.buy; }
            else if (c.sell != 0) { position = -1; entry = c.sell; }
            continue;
        }
        if (position > 0 && c.sell != 0) {
            c.profit = c.sell - entry; total += c.profit;
            if (c.state < 0) { position = -1; entry = c.sell; } else { position = 0; entry = 0; }
        } else if (position < 0 && c.buy != 0) {
            c.profit = entry - c.buy; total += c.profit;
            if (c.state > 0) { position = 1; entry = c.buy; } else { position = 0; entry = 0; }
        }
    }
}

// A daily close determines the target. The order is filled at the next open,
// so these strategies never trade using information from the same close.
void fill_next_open(std::vector<Candle>& rows, const std::vector<int>& target, double extra) {
    for (size_t i = 1; i < rows.size(); ++i) {
        const int previous = i > 1 ? target[i - 2] : 0;
        const int wanted = target[i - 1];
        rows[i].state = wanted;
        if (wanted == previous) continue;
        if (rows[i].open <= 0) throw std::runtime_error("行情缺少有效开盘价，无法执行次日成交");
        if (wanted > previous) rows[i].buy = rows[i].open + extra;
        else rows[i].sell = rows[i].open - extra;
    }
}

void dual_moving_average(std::vector<Candle>& rows, double extra, const StrategyParameters& p) {
    const size_t fast = p.fast_period, slow = p.slow_period;
    std::vector<int> target(rows.size());
    double fast_sum = 0, slow_sum = 0;
    for (size_t i = 0; i < rows.size(); ++i) {
        fast_sum += rows[i].close;
        slow_sum += rows[i].close;
        if (i >= fast) fast_sum -= rows[i - fast].close;
        if (i >= slow) slow_sum -= rows[i - slow].close;
        if (i + 1 < slow) continue;
        rows[i].mid = fast_sum / fast;
        rows[i].top = slow_sum / slow;
        const double spread = rows[i].mid - rows[i].top;
        target[i] = spread > 0 ? 1 : (spread < 0 ? -1 : (i ? target[i - 1] : 0));
    }
    fill_next_open(rows, target, extra);
}

void bollinger_reversion(std::vector<Candle>& rows, double extra, const StrategyParameters& p) {
    const size_t period = p.band_period;
    std::vector<int> target(rows.size());
    for (size_t i = period - 1; i < rows.size(); ++i) {
        double sum = 0;
        for (size_t j = i + 1 - period; j <= i; ++j) sum += rows[j].close;
        const double mid = sum / period;
        double squared = 0;
        for (size_t j = i + 1 - period; j <= i; ++j) squared += std::pow(rows[j].close - mid, 2);
        const double sd = std::sqrt(squared / period);
        rows[i].mid = mid;
        rows[i].top = mid + p.band_width * sd;
        rows[i].bottom = mid - p.band_width * sd;
        const int prior = i ? target[i - 1] : 0;
        if (prior > 0) target[i] = rows[i].close >= mid ? 0 : 1;
        else if (prior < 0) target[i] = rows[i].close <= mid ? 0 : -1;
        else target[i] = rows[i].close < rows[i].bottom ? 1 : (rows[i].close > rows[i].top ? -1 : 0);
    }
    fill_next_open(rows, target, extra);
}

void turtle(std::vector<Candle>& rows, double extra, const StrategyParameters& p) {
    const size_t entry_period = p.entry_period, exit_period = p.exit_period;
    std::vector<int> target(rows.size());
    for (size_t i = entry_period; i < rows.size(); ++i) {
        double entry_high = rows[i - entry_period].high;
        double entry_low = rows[i - entry_period].low;
        double exit_high = rows[i - exit_period].high;
        double exit_low = rows[i - exit_period].low;
        for (size_t j = i - entry_period; j < i; ++j) {
            entry_high = std::max(entry_high, rows[j].high);
            entry_low = std::min(entry_low, rows[j].low);
        }
        for (size_t j = i - exit_period; j < i; ++j) {
            exit_high = std::max(exit_high, rows[j].high);
            exit_low = std::min(exit_low, rows[j].low);
        }
        rows[i].top = entry_high;
        rows[i].bottom = entry_low;
        const int prior = target[i - 1];
        if (prior > 0) target[i] = rows[i].close < exit_low ? 0 : 1;
        else if (prior < 0) target[i] = rows[i].close > exit_high ? 0 : -1;
        else target[i] = rows[i].close > entry_high ? 1 : (rows[i].close < entry_low ? -1 : 0);
    }
    fill_next_open(rows, target, extra);
}

void intraday_strategy(std::vector<Candle>& rows, StrategyMode mode, double extra, const StrategyParameters& p) {
    size_t first = 0;
    while (first < rows.size()) {
        const std::string day = rows[first].date.substr(0, 10);
        size_t end = first + 1;
        while (end < rows.size() && rows[end].date.substr(0, 10) == day) ++end;
        const double high = rows[first].previous_high;
        const double low = rows[first].previous_low;
        const double close = rows[first].previous_close;
        if (high <= 0 || low <= 0 || close <= 0 || end - first < 3) { first = end; continue; }
        double upper = high, lower = low;
        double sell_setup = 0, buy_setup = 0, sell_enter = 0, buy_enter = 0;
        if (mode == StrategyMode::DualThrust) {
            const double range = std::max(high - close, close - low);
            upper = rows[first].open + p.dual_up * range;
            lower = rows[first].open - p.dual_down * range;
        } else if (mode == StrategyMode::RBreaker) {
            sell_setup = high + p.observe * (close - low);
            buy_setup = low - p.observe * (high - close);
            sell_enter = (1 + p.reversal) / 2 * (high + low) - p.reversal * low;
            buy_enter = (1 + p.reversal) / 2 * (high + low) - p.reversal * high;
            upper = sell_setup + p.breakout * (sell_setup - buy_setup);
            lower = buy_setup - p.breakout * (sell_setup - buy_setup);
        }
        int position = 0;
        int pending = 0;
        double running_high = rows[first].open, running_low = rows[first].open;
        for (size_t i = first; i < end; ++i) {
            auto& bar = rows[i];
            bar.top = upper;
            bar.bottom = lower;
            if (pending != position) {
                if (bar.open <= 0) throw std::runtime_error("分钟行情缺少有效开盘价");
                if (pending > position) bar.buy = bar.open + extra;
                else bar.sell = bar.open - extra;
                position = pending;
            }
            bar.state = position;
            running_high = std::max(running_high, bar.high);
            running_low = std::min(running_low, bar.low);
            if (i + 2 < end) {
                int wanted = position;
                if (mode == StrategyMode::Fieri) {
                    if (position == 0) wanted = bar.close > upper ? 1 : (bar.close < lower ? -1 : 0);
                } else if (mode == StrategyMode::DualThrust) {
                    if (bar.close > upper) wanted = 1;
                    else if (bar.close < lower) wanted = -1;
                } else {
                    if (position > 0 && running_high > sell_setup && bar.close < sell_enter) wanted = -1;
                    else if (position < 0 && running_low < buy_setup && bar.close > buy_enter) wanted = 1;
                    else if (position == 0 && bar.close > upper) wanted = 1;
                    else if (position == 0 && bar.close < lower) wanted = -1;
                }
                pending = wanted;
            }
        }
        auto& last = rows[end - 1];
        if (position > 0) last.sell = last.close - extra;
        else if (position < 0) last.buy = last.close + extra;
        last.state = 0;
        first = end;
    }
}
}

BacktestResult run_backtest(std::vector<Candle> rows, StrategyMode mode, const std::string& buffer,
                            const std::string& provider, const std::string& start_date, const StrategyParameters& parameters) {
    if (mode == StrategyMode::Bollinger || mode == StrategyMode::Macd)
        return run_legacy_backtest(std::move(rows), mode, buffer, provider, start_date);
    if (rows.empty()) throw std::runtime_error("没有获取到行情数据");
    const double extra = buffer.empty() ? parameters.slippage : parse_buffer(buffer);
    if (!std::isfinite(extra) || extra < 0) throw std::runtime_error("成交滑点必须是非负有限数值");
    validate_strategy_parameters(mode, parameters);
    if (mode == StrategyMode::DualMovingAverage) dual_moving_average(rows, extra, parameters);
    else if (mode == StrategyMode::BollingerReversion) bollinger_reversion(rows, extra, parameters);
    else if (mode == StrategyMode::Turtle) turtle(rows, extra, parameters);
    else if (mode == StrategyMode::Fieri || mode == StrategyMode::DualThrust || mode == StrategyMode::RBreaker)
        intraday_strategy(rows, mode, extra, parameters);
    if (mode != StrategyMode::Bollinger && mode != StrategyMode::Macd && !start_date.empty()) {
        auto date_key = [](std::string value) {
            value.erase(std::remove(value.begin(), value.end(), '-'), value.end());
            return value.substr(0, 8);
        };
        for (auto& row : rows) if (date_key(row.date) < start_date) row.buy = row.sell = 0;
        double total = 0;
        settle_profit(rows, total);
        rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Candle& row) {
            return date_key(row.date) < start_date;
        }), rows.end());
        return BacktestResult{std::move(rows), total, provider, "计算完成"};
    }
    double total = 0; settle_profit(rows, total); return BacktestResult{std::move(rows), total, provider, "计算完成"};
}
