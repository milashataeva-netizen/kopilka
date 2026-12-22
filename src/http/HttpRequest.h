#pragma once
#include <map>
#include <string>

struct Request {
    std::string method;
    std::string path;
    std::string query;
    std::string body;
    std::string ip;
    std::map<std::string, std::string> headers;
};
