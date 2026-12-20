#pragma once

#include "model.h"

BacktestResult run_legacy_backtest(std::vector<Candle> rows, StrategyMode mode,
    const std::string& parameter, const std::string& provider, const std::string& start_date);
