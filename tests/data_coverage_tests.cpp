#include "data_coverage.h"

#include <cassert>

int main() {
    Candle first, last;
    first.date = "2026-11-05 10:05:00";
    last.date = "2026-11-26 15:00:00";
    const std::vector<Candle> rows{first, last};
    Query query;
    query.start_date = "20250101";
    query.end_date = "20261231";
    auto coverage = describe_data_coverage(rows, query);
    assert(coverage.limited);
    assert(coverage.message.find(first.date) != std::string::npos);
    assert(coverage.message.find(last.date) != std::string::npos);

    query.start_date = "20261105";
    query.end_date = "20261126";
    assert(!describe_data_coverage(rows, query).limited);
    // Pre-roll bars do not count as available data in the requested window.
    query.start_date = "20261201";
    query.end_date = "20261231";
    bool rejected = false;
    try { describe_data_coverage(rows, query); }
    catch (const std::runtime_error& error) {
        rejected = true;
        assert(std::string(error.what()).find(first.date) != std::string::npos);
    }
    assert(rejected);

    query.start_date = "20200101";
    query.end_date = "20200131";
    rejected = false;
    try { describe_data_coverage(rows, query); }
    catch (const std::runtime_error&) { rejected = true; }
    assert(rejected);
}
