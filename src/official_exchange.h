#pragma once

#include "model.h"

#include <string>
#include <vector>

class OfficialExchangeProvider {
public:
    std::vector<Candle> fetch(const Query& query) const;
};
