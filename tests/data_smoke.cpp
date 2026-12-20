#include "data.h"
#include "strategy.h"

#include <cassert>
#include <iostream>
#include <exception>
#include <ctime>

int main() {
    Query query;
    query.mode = StrategyMode::Fieri;
    query.main_code = "RB0";
    std::time_t start = std::time(nullptr) - 365 * 24 * 60 * 60;
    std::tm date{};
    localtime_s(&date, &start);
    char date_text[9]{};
    std::strftime(date_text, sizeof(date_text), "%Y%m%d", &date);
    query.start_date = date_text;
    query.end_date = "20991231";
    try {
        DataCoverage coverage;
        auto rows = DataProvider{}.fetch(query, &coverage);
        assert(coverage.limited);
        assert(!coverage.message.empty());
        assert(!rows.empty());
        assert(rows.front().previous_high > 0);
        std::cout << rows.size() << " " << rows.front().date << " " << rows.back().date << '\n';
        for (const auto mode : {StrategyMode::Fieri, StrategyMode::DualThrust, StrategyMode::RBreaker}) {
            auto result = run_backtest(rows, mode, "0", "Sina 5m", query.start_date);
            assert(!result.rows.empty());
            assert(result.rows.size() <= rows.size());
            std::cout << static_cast<int>(mode) << " " << result.total_profit << '\n';
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
