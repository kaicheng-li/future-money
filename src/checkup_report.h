#pragma once
#include "core/checkup.h"
#include <string>
struct SavedReport { std::string id, hash, path, payload, data_hash; };
SavedReport save_checkup_report(const checkup::Assessment& assessment, const Query& query,
                               const checkup::Settings& settings, const std::string& provider,
                               const std::string& coverage, long long user_id);
std::string report_directory(long long user_id);
