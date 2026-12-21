#pragma once

#include "model.h"
#include "data_coverage.h"

#include <string>
#include <vector>

class DataProvider {
public:
    std::vector<Candle> fetch(const Query& query, DataCoverage* coverage = nullptr) const;
};
