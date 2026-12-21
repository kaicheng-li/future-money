#pragma once

#include <string>

enum class StrategyMode { Bollinger, Macd, DualMovingAverage, BollingerReversion, Turtle,
                          Fieri, DualThrust, RBreaker, AtrChannel, Momentum, RsiReversion, MovingAverageAtr };

struct StrategyParameters {
    int boll_period = 26;
    int macd_fast = 12;
    int macd_slow = 26;
    int macd_signal = 9;
    bool add_enabled = false;
    double add_ratio = 0;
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
};
