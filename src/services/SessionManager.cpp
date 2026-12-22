#include "../App.h"
#include "SessionManager.h"
#include "../utils/SecurityUtils.h"
#include "../utils/HttpUtils.h"
#include <cstdlib>
#include <ctime>
std::string SessionManager::create(long long uid) {
    std::string token = randomHex(32);
    long long exp = (long long)time(nullptr) + (long long)cfg.sessionDays * 86400;
    db.run("DELETE FROM sessions WHERE expires_at < ?", {(long long)time(nullptr)});
    db.run("INSERT INTO sessions(token_hash,user_id,expires_at) VALUES(?,?,?)", {sha256hex(token), uid, exp});
    return token;
}
bool SessionManager::authenticate(const Request& rq, long long& uid, std::string* tokenHash) {
    auto it = rq.headers.find("authorization");
    if (it == rq.headers.end()) return false;
    const std::string& v = it->second;
    if (v.size() < 8 || lower(v.substr(0, 7)) != "bearer ") return false;
    std::string th = sha256hex(trim(v.substr(7)));
    std::vector<Row> rows;
    db.run("SELECT user_id FROM sessions WHERE token_hash=? AND expires_at>?", {th, (long long)time(nullptr)}, &rows);
    if (rows.empty()) return false;
    uid = std::atoll(rows[0][0].c_str());
    if (tokenHash) *tokenHash = th;
    return true;
}

