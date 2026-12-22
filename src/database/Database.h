#pragma once
#include <sqlite3.h>
#include <mutex>
#include <string>
#include <variant>
#include <vector>

using Param = std::variant<std::string, long long>;
using Row = std::vector<std::string>;

class Database {
public:
    sqlite3* h = nullptr;
    std::mutex m;
    Database() = default;
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;
    ~Database();
    void open(const std::string& path, const std::string& schemaFile);
    bool run(const std::string& sql, const std::vector<Param>& params,
             std::vector<Row>* rows = nullptr, int* code = nullptr);
    long long lastId();
};

extern Database db;
