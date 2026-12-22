#include "Config.h"
#include <cstdlib>

Config cfg;

std::string envOr(const char* key, const std::string& fallback) {
    const char* value = std::getenv(key);
    return value && *value ? std::string(value) : fallback;
}

void configureFromEnv() {
    cfg.bind = envOr("KOPILKA_BIND", cfg.bind);
    cfg.port = std::atoi(envOr("PORT", envOr("KOPILKA_PORT", "8080")).c_str());
    cfg.publicDir = envOr("KOPILKA_PUBLIC", cfg.publicDir);
    cfg.dbPath = envOr("KOPILKA_DB", cfg.dbPath);
    cfg.schemaPath = envOr("KOPILKA_SCHEMA", cfg.schemaPath);
}
