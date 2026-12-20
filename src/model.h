#pragma once

#include <string>
#include <vector>

enum class StrategyMode { Bollinger, Macd, DualMovingAverage, BollingerReversion, Turtle,
                          Fieri, DualThrust, RBreaker };

struct StrategyParameters {
    int fast_period = 10;
    int slow_period = 30;
    int band_period = 20;
    double band_width = 2;
    int entry_period = 20;
    int exit_period = 10;
    int bar_minutes = 5;
    double dual_up = 0.7;
    double dual_down = 0.7;
    double observe = 0.35;
    double reversal = 0.07;
    double breakout = 0.25;
    double slippage = 0;
};

struct Query {
    StrategyMode mode = StrategyMode::Bollinger;
    std::string main_code;
    std::string contract_code;
    std::string buffer;
    std::string start_date;
    std::string end_date;
    std::string exchange;
    StrategyParameters parameters;
};

struct Candle {
    std::string date;
    double open = 0;
    double high = 0;
    double low = 0;
    double close = 0;
    double volume = 0;
    double open_interest = 0;
    double settle = 0;
    double previous_high = 0;
    double previous_low = 0;
    double previous_close = 0;
    double mid = 0;
    double top = 0;
    double bottom = 0;
    double diff = 0;
    double dea = 0;
    double macd = 0;
    int state = 0;
    double buy = 0;
    double sell = 0;
    double profit = 0;
    std::string note;
    // The original pandas outputs distinguish an empty cell from numeric zero.
    bool buy_empty = false;
    bool sell_empty = false;
    bool profit_empty = false;
};

struct BacktestResult {
    std::vector<Candle> rows;
    double total_profit = 0;
    std::string provider;
    std::string message;
    std::string data_notice;
    bool limited_data = false;
};
