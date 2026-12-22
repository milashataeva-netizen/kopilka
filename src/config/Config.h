#pragma once
#include <cstddef>
#include <string>

struct Config {
    std::string bind = "127.0.0.1";
    int port = 8080;
    std::string publicDir = "public";
    std::string dbPath = "kopilka.db";
    std::string schemaPath = "schema.sql";
    size_t maxBody = 6 * 1024 * 1024;
    int sessionDays = 30;
    int pbkdf2Iter = 150000;
};

extern Config cfg;
std::string envOr(const char* key, const std::string& fallback);
void configureFromEnv();
