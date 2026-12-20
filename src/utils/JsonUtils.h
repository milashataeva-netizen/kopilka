#pragma once
#include <map>
#include <string>

class JsonUtils {
public:
    static std::string jsonEscape(const std::string& value);
    static bool parseFlatJson(const std::string& source, std::map<std::string, std::string>& result);
};
