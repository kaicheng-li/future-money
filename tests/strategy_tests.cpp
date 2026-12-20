#include "strategy.h"
#include "strategy_parameters.h"

#include <cassert>
#include <cmath>
#include <vector>

static std::vector<Candle> flat(size_t count, double close = 100) {
    std::vector<Candle> rows(count);
    for (auto& row : rows) {
        row.open = row.high = row.low = row.close = close;
    }
    return rows;
}

int main() {
    {
        auto p = parse_strategy_parameters(StrategyMode::DualMovingAverage, {"2", "3", "", "0.5"});
        auto rows = flat(5);
        rows[2].close = 120;
        rows[3].open = 121;
        auto result = run_backtest(rows, StrategyMode::DualMovingAverage, "", "test", "", p);
        assert(std::abs(result.rows[2].mid - 110) < 1e-9);
        assert(result.rows[3].buy == 121.5);
    }
    {
        auto p = parse_strategy_parameters(StrategyMode::BollingerReversion, {"5", "1", "", "0"});
        auto rows = flat(7);
        rows[4].close = 70;
        auto result = run_backtest(rows, StrategyMode::BollingerReversion, "", "test", "", p);
        assert(result.rows[4].mid == 94);
        assert(result.rows[4].bottom == 82);
        assert(result.rows[5].buy == 100);
    }
    {
        auto p = parse_strategy_parameters(StrategyMode::Turtle, {"3", "2", "", "0"});
        auto rows = flat(6);
        rows[3].close = 110;
        auto result = run_backtest(rows, StrategyMode::Turtle, "", "test", "", p);
        assert(result.rows[4].buy == 100);
    }
    {
        auto p = parse_strategy_parameters(StrategyMode::DualThrust, {"0.2", "0.4", "15", "0"});
        auto rows = flat(4);
        for (auto& row : rows) {
            row.date = "2026-11-25 09:15:00";
            row.previous_high = 110; row.previous_low = 90; row.previous_close = 100;
        }
        auto result = run_backtest(rows, StrategyMode::DualThrust, "", "test", "", p);
        assert(result.rows[0].top == 102);
        assert(result.rows[0].bottom == 96);
        assert(p.bar_minutes == 15);
        p = parse_strategy_parameters(StrategyMode::RBreaker, {"0.1", "0.2", "0.3", "0"});
        result = run_backtest(rows, StrategyMode::RBreaker, "", "test", "", p);
        assert(std::abs(result.rows[0].top - 117.6) < 1e-9);
        assert(std::abs(result.rows[0].bottom - 82.4) < 1e-9);
    }
    {
        auto p = parse_strategy_parameters(StrategyMode::Fieri, {"30", "", "", "1"});
        assert(p.bar_minutes == 30 && p.slippage == 1);
        bool rejected = false;
        try { parse_strategy_parameters(StrategyMode::DualMovingAverage, {"30", "10", "", "0"}); }
        catch (const std::runtime_error&) { rejected = true; }
        assert(rejected);
        rejected = false;
        try { parse_strategy_parameters(StrategyMode::Fieri, {"2", "", "", "0"}); }
        catch (const std::runtime_error&) { rejected = true; }
        assert(rejected);
        rejected = false;
        try { parse_strategy_parameters(StrategyMode::Turtle, {"2.5", "2", "", "0"}); }
        catch (const std::runtime_error&) { rejected = true; }
        assert(rejected);
    }
    {
        auto rows = flat(35);
        rows[29].close = 120;
        rows[30].open = 121;
        auto result = run_backtest(rows, StrategyMode::DualMovingAverage, "1", "test");
        assert(result.rows[29].buy == 0);
        assert(result.rows[30].buy == 122);
    }
    {
        auto rows = flat(24);
        rows[19].close = rows[19].low = 70;
        rows[20].open = 72;
        auto result = run_backtest(rows, StrategyMode::BollingerReversion, "0", "test");
        assert(result.rows[19].buy == 0);
        assert(result.rows[20].buy == 72);
    }
    {
        auto rows = flat(24);
        rows[20].close = rows[20].high = 110;
        rows[21].open = 111;
        auto result = run_backtest(rows, StrategyMode::Turtle, "0", "test");
        assert(result.rows[20].buy == 0);
        assert(result.rows[21].buy == 111);
    }
    {
        auto rows = flat(4);
        for (size_t i = 0; i < rows.size(); ++i) {
            rows[i].date = "2026-11-25 09:" + std::to_string(5 * (i + 1)) + ":00";
            rows[i].previous_high = 105;
            rows[i].previous_low = 95;
            rows[i].previous_close = 100;
        }
        rows[0].close = 106;
        rows[1].open = 107;
        rows[3].close = 108;
        auto result = run_backtest(rows, StrategyMode::Fieri, "0", "test");
        assert(result.rows[0].buy == 0);
        assert(result.rows[1].buy == 107);
        assert(result.rows[3].sell == 108);
        assert(result.total_profit == 1);
    }
    {
        auto rows = flat(4);
        for (size_t i = 0; i < rows.size(); ++i) {
            rows[i].date = "2026-11-25 09:05:00";
            rows[i].previous_high = 110;
            rows[i].previous_low = 90;
            rows[i].previous_close = 100;
        }
        rows[0].close = 108;
        rows[1].open = 109;
        auto result = run_backtest(rows, StrategyMode::DualThrust, "0", "test");
        assert(result.rows[1].buy == 109);
    }
    {
        auto rows = flat(4);
        for (auto& row : rows) {
            row.date = "2026-11-25 09:05:00";
            row.previous_high = 110;
            row.previous_low = 90;
            row.previous_close = 100;
        }
        rows[0].close = 122;
        rows[1].open = 123;
        auto result = run_backtest(rows, StrategyMode::RBreaker, "0", "test");
        assert(result.rows[0].buy == 0);
        assert(result.rows[1].buy == 123);
    }
}
