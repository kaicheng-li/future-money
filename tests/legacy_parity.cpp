#include "strategy.h"

#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>

// 用法: legacy_parity <行情文件: 日期 收盘价> <BOLL|MACD> <参数文件(第一行为指标输入)> <开始日期>
int main(int argc, char** argv) {
    if (argc != 5) return 2;
    std::ifstream input(argv[1]);
    std::vector<Candle> rows;
    std::string line;
    while (std::getline(input, line)) {
        std::istringstream in(line);
        Candle row;
        in >> row.date >> row.close;
        row.open = row.high = row.low = row.close;
        rows.push_back(row);
    }
    std::string parameter;
    std::ifstream parameter_file(argv[3]);
    std::getline(parameter_file, parameter);
    try {
        auto result = run_backtest(rows, std::string(argv[2]) == "BOLL" ? StrategyMode::Bollinger : StrategyMode::Macd,
            parameter, "test", argv[4]);
        std::cout << "OK\n" << std::setprecision(17) << result.total_profit << '\n';
        for (const auto& row : result.rows)
            std::cout << row.state << ',' << row.buy << ',' << row.sell << ',' << row.profit << ','
                << row.buy_empty << ',' << row.sell_empty << ',' << row.profit_empty << ',' << (row.note.empty() ? 0 : 1) << '\n';
    } catch (const std::exception&) { std::cout << "ERROR\n"; }
}
