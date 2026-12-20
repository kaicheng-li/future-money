#include "backtest_service.h"

#include "data.h"
#include "strategy.h"
#include "strategy_parameters.h"

#include <utility>
#include <sstream>

BacktestRun BacktestService::run(const Query& query) const {
    DataProvider provider;
    validate_strategy_parameters(query.mode, query.parameters);
    DataCoverage coverage;
    auto rows = provider.fetch(query, &coverage);
    auto result = run_backtest(
        std::move(rows),
        query.mode,
        query.buffer,
        coverage.source,
        query.start_date, query.parameters);
    result.data_notice = coverage.message;
    result.limited_data = coverage.limited;
    const auto& p = query.parameters;
    std::ostringstream description;
    switch (query.mode) {
    case StrategyMode::DualMovingAverage: description << "双均线：快线 " << p.fast_period << " 日，慢线 " << p.slow_period << " 日"; break;
    case StrategyMode::BollingerReversion: description << "布林均值回归：" << p.band_period << " 日，标准差倍数 " << p.band_width; break;
    case StrategyMode::Turtle: description << "海龟：入场 " << p.entry_period << " 日，离场 " << p.exit_period << " 日"; break;
    case StrategyMode::Fieri: description << "菲阿里四价：" << p.bar_minutes << " 分钟，昨日高低点突破"; break;
    case StrategyMode::DualThrust: description << "Dual Thrust：K1=" << p.dual_up << "，K2=" << p.dual_down << "，" << p.bar_minutes << " 分钟"; break;
    case StrategyMode::RBreaker: description << "R-Breaker：观察 " << p.observe << "，反转 " << p.reversal << "，突破 " << p.breakout << "，5 分钟"; break;
    default: break;
    }
    if (!description.str().empty()) {
        description << "；成交滑点 " << p.slippage << " 点";
        result.message = description.str();
    }
    auto analytics = analyze_backtest(result);
    return BacktestRun{std::move(result), std::move(analytics)};
}

bool BacktestService::export_csv_file(const std::string& path, const BacktestResult& result, std::string& error) const {
    return export_csv(path, result, error);
}
