#include "data.h"

#include "official_exchange.h"

#include <fstream>
#include <iomanip>

std::vector<Candle> DataProvider::fetch(const Query& query) const {
    return OfficialExchangeProvider{}.fetch(query);
}

std::string csv_escape(const std::string& value) {
    if (value.find_first_of(",\"\n") == std::string::npos) return value;
    return "\"" + value + "\"";
}

bool export_csv(const std::string& path, const BacktestResult& result, std::string& error) {
    std::ofstream out(path, std::ios::binary);
    if (!out) { error = "无法写入 CSV 文件"; return false; }
    out << "date,open,high,low,close,volume,open_interest,settle,mid,top,bottom,diff,dea,macd,state,buy,sell,profit\n";
    out << std::setprecision(12);
    for (const auto& c : result.rows) {
        out << csv_escape(c.date) << ',' << c.open << ',' << c.high << ',' << c.low << ',' << c.close << ','
            << c.volume << ',' << c.open_interest << ',' << c.settle << ',' << c.mid << ',' << c.top << ','
            << c.bottom << ',' << c.diff << ',' << c.dea << ',' << c.macd << ',' << c.state << ',' << c.buy
            << ',' << c.sell << ',' << c.profit << "\n";
    }
    return true;
}
