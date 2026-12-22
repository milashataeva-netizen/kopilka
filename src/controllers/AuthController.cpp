#include "App.h"
#include "AuthController.h"
#include "../services/SessionManager.h"
#include "../services/RateLimiter.h"
#include "../services/AuthService.h"
#include "../utils/SecurityUtils.h"
#include "../utils/HttpUtils.h"
#include "utils/JsonUtils.h"
#include "utils/Validation.h"
#include <openssl/crypto.h>
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>
std::string userJson(const std::string& name, const std::string& email) {
    return "{\"name\":\"" + JsonUtils::jsonEscape(name) + "\",\"email\":\"" + JsonUtils::jsonEscape(email) + "\"}";
}

Response sessionReply(long long uid, const std::string& name, const std::string& email) {
    std::vector<Row> d;
    db.run("SELECT data FROM user_finance_data WHERE user_id=?", {uid}, &d);
    std::string token = SessionManager::create(uid);
    return jsonOk("{\"token\":\"" + token + "\",\"user\":" + userJson(name, email) + ",\"data\":" +
                  (d.empty() ? std::string(DEFAULT_DATA) : d[0][0]) + "}");
}

Response AuthController::registerUser(const Request& rq) {
    if (RateLimiter::isBlocked(rq.ip)) return jsonErr(429, "Слишком много попыток. Подождите несколько минут.");
    std::map<std::string, std::string> b;
    if (!JsonUtils::parseFlatJson(rq.body, b)) return jsonErr(400, "Некорректный запрос");
    std::string name = trim(b["name"]), email = lower(trim(b["email"])), pw = b["password"];
    if (name.empty()) return jsonErr(400, "Введите имя");
    if (utf8Len(name) > 60) return jsonErr(400, "Имя слишком длинное (до 60 символов)");
    if (!Validation::validEmail(email)) return jsonErr(400, "Введите корректный email");
    if (utf8Len(pw) < 8) return jsonErr(400, "Пароль должен быть не короче 8 символов");
    if (pw.size() > 200) return jsonErr(400, "Пароль слишком длинный");
    if (b.count("password2") && b["password2"] != pw) return jsonErr(400, "Пароли не совпадают");

    int code = 0;
    bool ok = db.run("INSERT INTO profiles(name,email,pass_hash) VALUES(?,?,?)", {name, email, AuthService::hashPassword(pw)}, nullptr, &code);
    if (!ok) {
        RateLimiter::recordFailure(rq.ip);
        if ((code & 0xFF) == SQLITE_CONSTRAINT) return jsonErr(409, "Пользователь с таким email уже существует");
        return jsonErr(500, "Ошибка базы данных");
    }
    long long uid = db.lastId();
    db.run("INSERT INTO user_finance_data(user_id,data) VALUES(?,?)", {uid, std::string(DEFAULT_DATA)});
    return sessionReply(uid, name, email);
}

Response AuthController::login(const Request& rq) {
    if (RateLimiter::isBlocked(rq.ip)) return jsonErr(429, "Слишком много попыток. Подождите несколько минут.");
    std::map<std::string, std::string> b;
    if (!JsonUtils::parseFlatJson(rq.body, b)) return jsonErr(400, "Некорректный запрос");
    std::string email = lower(trim(b["email"])), pw = b["password"];
    if (email.empty() || pw.empty()) return jsonErr(400, "Введите email и пароль");
    if (pw.size() > 200) return jsonErr(401, "Неверный email или пароль");
    std::vector<Row> r;
    db.run("SELECT id,name,pass_hash FROM profiles WHERE email=?", {email}, &r);
    // Без утечки по времени: для несуществующего email считаем хеш впустую.
    static const std::string dummy = hashPassword("dummy-password");
    bool ok = r.empty() ? (AuthService::verifyPassword(pw, dummy), false) : AuthService::verifyPassword(pw, r[0][2]);
    if (!ok) { RateLimiter::recordFailure(rq.ip); return jsonErr(401, "Неверный email или пароль"); }
    RateLimiter::reset(rq.ip);
    return sessionReply(std::atoll(r[0][0].c_str()), r[0][1], email);
}

Response AuthController::logout(const Request& rq) {
    long long uid;
    std::string th;
    if (SessionManager::authenticate(rq, uid, &th)) db.run("DELETE FROM sessions WHERE token_hash=?", {th});
    return jsonOk("{\"ok\":true}");
}
