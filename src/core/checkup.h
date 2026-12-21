#pragma once
#include "model.h"
#include <map>
#include <vector>

namespace checkup {
inline constexpr const char* version = "1.1.0";
struct Fee { double fixed = 0, rate = 0; };
struct Contract {
    std::string symbol, exchange;
    double multiplier = 10, tick = 1, margin = .1, limit = .1;
    Fee open, close, today;
};
struct Settings {
    Contract contract;
    double capital = 100000, slippage_ticks = 1;
    int lots = 1;
};
struct Trade {
    std::string entry_time, exit_time, entry_signal, exit_signal, reason, entry_reason;
    int direction = 0, lots = 1;
    double entry = 0, exit = 0, gross = 0, commission = 0, slippage = 0, net = 0, margin = 0;
    size_t holding_bars = 0;
};
struct Metrics {
    double net = 0, annual_return = 0, volatility = 0, sharpe = 0, sortino = 0, calmar = 0;
    double drawdown = 0, drawdown_percent = 0, win_rate = 0, payoff = 0, profit_factor = 0;
    double average_holding = 0, max_margin = 0;
    size_t trades = 0, max_losses = 0, drawdown_bars = 0;
    std::map<std::string, double> yearly, monthly;
};
struct Result {
    std::vector<Candle> rows;
    std::vector<Trade> trades;
    std::vector<double> equity, drawdown, margin;
    Metrics metrics;
    bool valid = true;
    std::string notice;
};
struct Check { std::string name, status, evidence; };
struct Scan { double x = 0, y = 0, net = 0; };
struct Assessment {
    Result baseline;
    std::vector<Check> checks;
    std::vector<Scan> scan;
    std::string verdict;
};
const std::vector<Contract>& contracts();
const Contract& contract_for(const std::string& symbol);
const char* strategy_name(StrategyMode mode);
Result backtest(const std::vector<Candle>& rows, const Query& query, const Settings& settings);
Assessment assess(const std::vector<Candle>& rows, const Query& query, const Settings& settings);
void calculate_metrics(Result& result, double capital);
}
