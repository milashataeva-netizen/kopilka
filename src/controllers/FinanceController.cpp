#include "../App.h"
#include "FinanceController.h"
#include "../services/SessionManager.h"
#include "../utils/DateUtils.h"
#include "../utils/HttpUtils.h"
#include <cstdlib>
Response FinanceController::getData(const Request& rq) {
    long long uid;
    if (!SessionManager::authenticate(rq, uid)) return jsonErr(401, "Требуется вход");
    std::vector<Row> p, d;
    db.run("SELECT name,email FROM profiles WHERE id=?", {uid}, &p);
    db.run("SELECT data,updated_at FROM user_finance_data WHERE user_id=?", {uid}, &d);
    if (p.empty()) return jsonErr(401, "Требуется вход");
    return jsonOk("{\"user\":" + userJson(p[0][0], p[0][1]) + ",\"data\":" + (d.empty() ? std::string(DEFAULT_DATA) : d[0][0]) +
                  ",\"updated_at\":\"" + (d.empty() ? "" : d[0][1]) + "\"}");
}

Response FinanceController::sync(const Request& rq) {
    long long uid;
    if (!SessionManager::authenticate(rq, uid)) return jsonErr(401, "Требуется вход");
    std::string body = trim(rq.body);
    if (body.size() < 2 || body.front() != '{' || body.back() != '}') return jsonErr(400, "Ожидается JSON-объект");
    std::string ts = nowIso();
    int code = 0;
    bool ok = db.run("INSERT INTO user_finance_data(user_id,data,updated_at) VALUES(?,?,?) "
                     "ON CONFLICT(user_id) DO UPDATE SET data=excluded.data, updated_at=excluded.updated_at",
                     {uid, body, ts}, nullptr, &code);
    if (!ok) return jsonErr((code & 0xFF) == SQLITE_CONSTRAINT ? 400 : 500, "Не удалось сохранить данные (некорректный JSON?)");
    return jsonOk("{\"ok\":true,\"updated_at\":\"" + ts + "\"}");
}

