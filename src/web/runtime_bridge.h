#pragma once
#include <string>
namespace runtime {
std::string http_request(const std::string& url,const std::string& body);
std::string data_directory();
std::string sha256(const std::string& value);
std::string report_nonce();
}
