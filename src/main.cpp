// Копилка — C++ бэкенд.
// Один файл, без внешних веб-фреймворков: HTTP/1.1 на сокетах, SQLite для хранения,
// OpenSSL для PBKDF2/SHA-256/случайных токенов.
//
// Маршруты:
//   POST /api/register   {name,email,password,password2?}  -> {token,user,data}
//   POST /api/login      {email,password}                  -> {token,user,data}
//   GET  /api/data       (Bearer)                          -> {user,data,updated_at}
//   POST|PUT /api/sync   (Bearer) тело = JSON-документ данных -> {ok,updated_at}
//   POST /api/logout     (Bearer)
//   GET  /*              статические файлы из ./public

#ifdef _WIN32
  #ifndef _WIN32_WINNT
    #define _WIN32_WINNT 0x0A00
  #endif
  #define WIN32_LEAN_AND_MEAN
  #define NOMINMAX
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #include <windows.h>
#endif
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <sqlite3.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#ifdef _WIN32
  using socket_t = SOCKET;
  #define CLOSESOCK closesocket
  #ifndef MSG_NOSIGNAL
    #define MSG_NOSIGNAL 0
  #endif
  #ifdef _MSC_VER
    using ssize_t = long long;
  #endif
#else
  #include <arpa/inet.h>
  #include <netinet/in.h>
  #include <signal.h>
  #include <sys/socket.h>
  #include <unistd.h>
  using socket_t = int;
  #define CLOSESOCK close
#endif
#ifdef _WIN32
  #define BAD_SOCKET(s) ((s) == INVALID_SOCKET)
#else
  #define BAD_SOCKET(s) ((s) < 0)
#endif

namespace fs = std::filesystem;

//Настройки
struct Config {
    std::string bind = "127.0.0.1";
    int port = 8080;
    std::string publicDir = "public";
    std::string dbPath = "kopilka.db";
    std::string schemaPath = "schema.sql";
    size_t maxBody = 6 * 1024 * 1024;        // максимум для документа данных
    int sessionDays = 30;
    int pbkdf2Iter = 150000;
} cfg;

static std::string envOr(const char* k, const std::string& d) {
    const char* v = std::getenv(k);
    return (v && *v) ? std::string(v) : d;
}

//Утилиты
static std::string toHex(const unsigned char* p, size_t n) {
    static const char* d = "0123456789abcdef";
    std::string s;
    s.reserve(n * 2);
    for (size_t i = 0; i < n; ++i) { s += d[p[i] >> 4]; s += d[p[i] & 15]; }
    return s;
}
static bool fromHex(const std::string& h, std::vector<unsigned char>& out) {
    if (h.size() % 2) return false;
    out.clear();
    for (size_t i = 0; i < h.size(); i += 2) {
        if (!isxdigit((unsigned char)h[i]) || !isxdigit((unsigned char)h[i + 1])) return false;
        out.push_back((unsigned char)std::stoi(h.substr(i, 2), nullptr, 16));
    }
    return true;
}
static std::string sha256hex(const std::string& s) {
    unsigned char md[EVP_MAX_MD_SIZE];
    unsigned int len = 0;
    EVP_Digest(s.data(), s.size(), md, &len, EVP_sha256(), nullptr);
    return toHex(md, len);
}
static std::string randomHex(size_t bytes) {
    std::vector<unsigned char> b(bytes);
    if (RAND_bytes(b.data(), (int)bytes) != 1) throw std::runtime_error("RAND_bytes failed");
    return toHex(b.data(), bytes);
}
static std::string pbkdf2Hex(const std::string& pw, const std::vector<unsigned char>& salt, int iter) {
    unsigned char out[32];
    PKCS5_PBKDF2_HMAC(pw.c_str(), (int)pw.size(), salt.data(), (int)salt.size(), iter, EVP_sha256(), 32, out);
    return toHex(out, 32);
}
static std::string hashPassword(const std::string& pw) {
    std::string saltHex = randomHex(16);
    std::vector<unsigned char> salt;
    fromHex(saltHex, salt);
    return "pbkdf2$" + std::to_string(cfg.pbkdf2Iter) + "$" + saltHex + "$" + pbkdf2Hex(pw, salt, cfg.pbkdf2Iter);
}
static bool verifyPassword(const std::string& pw, const std::string& stored) {
    // формат: pbkdf2$iter$salt$hash
    std::vector<std::string> parts;
    std::stringstream ss(stored);
    std::string item;
    while (std::getline(ss, item, '$')) parts.push_back(item);
    if (parts.size() != 4 || parts[0] != "pbkdf2") return false;
    int iter = std::atoi(parts[1].c_str());
    if (iter < 1000 || iter > 5000000) return false;
    std::vector<unsigned char> salt;
    if (!fromHex(parts[2], salt)) return false;
    std::string h = pbkdf2Hex(pw, salt, iter);
    return h.size() == parts[3].size() && CRYPTO_memcmp(h.data(), parts[3].data(), h.size()) == 0;
}

static std::string jsonEscape(const std::string& s) {
    std::string o;
    o.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
                else o += (char)c;
        }
    }
    return o;
}
static void appendUtf8(std::string& o, unsigned cp) {
    if (cp < 0x80) o += (char)cp;
    else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
    else { o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 0x3F)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
}

// Минимальный разбор плоского JSON-объекта: значения — строки или скаляры.
static bool parseFlatJson(const std::string& s, std::map<std::string, std::string>& out) {
    size_t i = 0, n = s.size();
    auto ws = [&] { while (i < n && isspace((unsigned char)s[i])) ++i; };
    auto str = [&](std::string& r) -> bool {
        if (i >= n || s[i] != '"') return false;
        ++i; r.clear();
        while (i < n && s[i] != '"') {
            if (s[i] == '\\') {
                if (++i >= n) return false;
                switch (s[i]) {
                    case 'n': r += '\n'; break; case 't': r += '\t'; break; case 'r': r += '\r'; break;
                    case 'b': r += '\b'; break; case 'f': r += '\f'; break;
                    case '/': r += '/'; break; case '\\': r += '\\'; break; case '"': r += '"'; break;
                    case 'u': {
                        if (i + 4 >= n) return false;
                        unsigned cp = (unsigned)strtoul(s.substr(i + 1, 4).c_str(), nullptr, 16);
                        i += 4;
                        if (cp >= 0xD800 && cp < 0xDC00 && i + 6 < n && s[i + 1] == '\\' && s[i + 2] == 'u') {
                            unsigned lo = (unsigned)strtoul(s.substr(i + 3, 4).c_str(), nullptr, 16);
                            if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); i += 6; }
                        }
                        appendUtf8(r, cp);
                        break;
                    }
                    default: return false;
                }
                ++i;
            } else r += s[i++];
        }
        if (i >= n) return false;
        ++i;
        return true;
    };
    ws();
    if (i >= n || s[i] != '{') return false;
    ++i; ws();
    if (i < n && s[i] == '}') return true;
    while (i < n) {
        ws();
        std::string k, v;
        if (!str(k)) return false;
        ws();
        if (i >= n || s[i] != ':') return false;
        ++i; ws();
        if (i < n && s[i] == '"') { if (!str(v)) return false; }
        else {
            size_t st = i;
            while (i < n && s[i] != ',' && s[i] != '}') {
                if (s[i] == '{' || s[i] == '[') return false;
                ++i;
            }
            v = s.substr(st, i - st);
            while (!v.empty() && isspace((unsigned char)v.back())) v.pop_back();
        }
        out[k] = v;
        ws();
        if (i < n && s[i] == ',') { ++i; continue; }
        if (i < n && s[i] == '}') return true;
        return false;
    }
    return false;
}

static std::string urlDecode(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            o += (char)std::stoi(s.substr(i + 1, 2), nullptr, 16);
            i += 2;
        } else if (s[i] == '+') o += ' ';
        else o += s[i];
    }
    return o;
}
static std::string lower(std::string s) {
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}
static std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) ++a;
    while (b > a && isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}
static std::string nowIso() {
    time_t t = time(nullptr);
    tm g;
#ifdef _WIN32
    gmtime_s(&g, &t);
#else
    gmtime_r(&t, &g);
#endif
    char b[32];
    strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", &g);
    return b;
}
static size_t utf8Len(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s) if ((c & 0xC0) != 0x80) ++n;
    return n;
}

//База данных
using Param = std::variant<std::string, long long>;
using Row = std::vector<std::string>;

class Db {
public:
    sqlite3* h = nullptr;
    std::mutex m;

    void open(const std::string& path, const std::string& schemaFile) {
        if (sqlite3_open(path.c_str(), &h) != SQLITE_OK) throw std::runtime_error("Не удалось открыть БД: " + path);
        sqlite3_busy_timeout(h, 5000);
        std::ifstream f(schemaFile);
        if (!f) throw std::runtime_error("Не найден файл схемы: " + schemaFile + " (запускайте из корня проекта)");
        std::stringstream ss;
        ss << f.rdbuf();
        char* err = nullptr;
        sqlite3_exec(h, "PRAGMA journal_mode=WAL; PRAGMA foreign_keys=ON; PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);
        if (sqlite3_exec(h, ss.str().c_str(), nullptr, nullptr, &err) != SQLITE_OK) {
            std::string e = err ? err : "?";
            sqlite3_free(err);
            throw std::runtime_error("Ошибка схемы: " + e);
        }
    }
    // Выполняет запрос. Возвращает false при ошибке SQLite (code — её код).
    bool run(const std::string& sql, const std::vector<Param>& params, std::vector<Row>* rows = nullptr, int* code = nullptr) {
        std::lock_guard<std::mutex> lk(m);
        sqlite3_exec(h, "PRAGMA foreign_keys=ON;", nullptr, nullptr, nullptr);
        sqlite3_stmt* st = nullptr;
        int rc = sqlite3_prepare_v2(h, sql.c_str(), -1, &st, nullptr);
        if (rc != SQLITE_OK) { if (code) *code = rc; return false; }
        for (size_t i = 0; i < params.size(); ++i) {
            if (auto s = std::get_if<std::string>(&params[i])) sqlite3_bind_text(st, (int)i + 1, s->c_str(), (int)s->size(), SQLITE_TRANSIENT);
            else sqlite3_bind_int64(st, (int)i + 1, std::get<long long>(params[i]));
        }
        while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
            if (rows) {
                Row r;
                int nc = sqlite3_column_count(st);
                for (int c = 0; c < nc; ++c) {
                    const unsigned char* t = sqlite3_column_text(st, c);
                    r.emplace_back(t ? (const char*)t : "");
                }
                rows->push_back(std::move(r));
            }
        }
        sqlite3_finalize(st);
        if (code) *code = rc;
        return rc == SQLITE_DONE;
    }
    long long lastId() { std::lock_guard<std::mutex> lk(m); return sqlite3_last_insert_rowid(h); }
} db;

//Данные нового аккаунта
static const char* DEFAULT_DATA = R"JSON({"v":1,"categories":{"expense":[
{"id":"e1","name":"Продукты","emoji":"🛒"},{"id":"e2","name":"Кафе и рестораны","emoji":"🍽️"},
{"id":"e3","name":"Транспорт","emoji":"🚌"},{"id":"e4","name":"Здоровье","emoji":"💊"},
{"id":"e5","name":"Одежда","emoji":"👕"},{"id":"e6","name":"Жильё","emoji":"🏠"},
{"id":"e7","name":"Развлечения","emoji":"🎬"},{"id":"e8","name":"Подписки","emoji":"🔁"},
{"id":"e9","name":"Другое","emoji":"📦"}],
"income":[
{"id":"i1","name":"Зарплата","emoji":"💼"},{"id":"i2","name":"Стипендия","emoji":"🎓"},
{"id":"i3","name":"Подработка","emoji":"🧰"},{"id":"i4","name":"Подарки","emoji":"🎁"},
{"id":"i5","name":"Возвраты","emoji":"↩️"},{"id":"i6","name":"Прочие доходы","emoji":"💰"}]},
"transactions":[],"budgets":[],"goals":[],"subscriptions":[]})JSON";

//HTTP
struct Request {
    std::string method, path, query, body, ip;
    std::map<std::string, std::string> headers;
};
struct Response {
    int status = 200;
    std::string type = "application/json; charset=utf-8";
    std::string body;
    std::vector<std::pair<std::string, std::string>> headers;
};

static const char* statusText(int c) {
    switch (c) {
        case 200: return "OK"; case 201: return "Created"; case 204: return "No Content";
        case 400: return "Bad Request"; case 401: return "Unauthorized"; case 403: return "Forbidden";
        case 404: return "Not Found"; case 405: return "Method Not Allowed"; case 409: return "Conflict";
        case 413: return "Payload Too Large"; case 429: return "Too Many Requests";
        case 503: return "Service Unavailable"; default: return "Internal Server Error";
    }
}
static Response jsonErr(int code, const std::string& msg) {
    Response r;
    r.status = code;
    r.body = "{\"error\":\"" + jsonEscape(msg) + "\"}";
    return r;
}
static Response jsonOk(const std::string& body, int code = 200) {
    Response r;
    r.status = code;
    r.body = body;
    return r;
}

static bool sendAll(socket_t fd, const char* p, size_t n) {
    while (n) {
        ssize_t k = send(fd, p, n, MSG_NOSIGNAL);
        if (k <= 0) return false;
        p += k; n -= (size_t)k;
    }
    return true;
}

static void writeResponse(socket_t fd, const Response& r, bool headOnly) {
    std::ostringstream o;
    o << "HTTP/1.1 " << r.status << " " << statusText(r.status) << "\r\n"
      << "Content-Type: " << r.type << "\r\n"
      << "Content-Length: " << r.body.size() << "\r\n"
      << "Connection: close\r\n"
      << "X-Content-Type-Options: nosniff\r\n"
      << "X-Frame-Options: DENY\r\n"
      << "Referrer-Policy: no-referrer\r\n"
      << "Content-Security-Policy: default-src 'self'; script-src 'self' https://cdn.jsdelivr.net 'wasm-unsafe-eval' blob:; "
         "worker-src 'self' blob:; style-src 'self' 'unsafe-inline'; img-src 'self' data: blob:; "
         "connect-src 'self' https: data: blob:; frame-ancestors 'none'; base-uri 'none'; form-action 'self'\r\n";
    if (r.type.rfind("application/json", 0) == 0) o << "Cache-Control: no-store\r\n";
    for (auto& h : r.headers) o << h.first << ": " << h.second << "\r\n";
    o << "\r\n";
    std::string head = o.str();
    if (!sendAll(fd, head.data(), head.size())) return;
    if (!headOnly) sendAll(fd, r.body.data(), r.body.size());
}

//Защита от перебора
struct Attempt { int fails = 0; time_t first = 0; };
static std::map<std::string, Attempt> g_attempts;
static std::mutex g_attMx;

static bool throttled(const std::string& ip) {
    std::lock_guard<std::mutex> lk(g_attMx);
    auto it = g_attempts.find(ip);
    if (it == g_attempts.end()) return false;
    if (time(nullptr) - it->second.first > 300) { g_attempts.erase(it); return false; }
    return it->second.fails >= 10;
}
static void noteFail(const std::string& ip) {
    std::lock_guard<std::mutex> lk(g_attMx);
    auto& a = g_attempts[ip];
    if (a.fails == 0 || time(nullptr) - a.first > 300) { a.fails = 0; a.first = time(nullptr); }
    ++a.fails;
    if (g_attempts.size() > 5000) g_attempts.clear();
}
static void noteOk(const std::string& ip) {
    std::lock_guard<std::mutex> lk(g_attMx);
    g_attempts.erase(ip);
}

//API
static std::string userJson(const std::string& name, const std::string& email) {
    return "{\"name\":\"" + jsonEscape(name) + "\",\"email\":\"" + jsonEscape(email) + "\"}";
}

static std::string newSession(long long uid) {
    std::string token = randomHex(32);
    long long exp = (long long)time(nullptr) + (long long)cfg.sessionDays * 86400;
    db.run("DELETE FROM sessions WHERE expires_at < ?", {(long long)time(nullptr)});
    db.run("INSERT INTO sessions(token_hash,user_id,expires_at) VALUES(?,?,?)", {sha256hex(token), uid, exp});
    return token;
}
static bool authUser(const Request& rq, long long& uid, std::string* tokenHash = nullptr) {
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

static bool validEmail(const std::string& e) {
    if (e.size() < 5 || e.size() > 254) return false;
    size_t at = e.find('@');
    if (at == std::string::npos || at == 0 || at != e.rfind('@')) return false;
    size_t dot = e.find('.', at);
    if (dot == std::string::npos || dot == at + 1 || dot + 1 >= e.size()) return false;
    for (unsigned char c : e) if (isspace(c) || c < 0x20) return false;
    return true;
}

static Response sessionReply(long long uid, const std::string& name, const std::string& email) {
    std::vector<Row> d;
    db.run("SELECT data FROM user_finance_data WHERE user_id=?", {uid}, &d);
    std::string token = newSession(uid);
    return jsonOk("{\"token\":\"" + token + "\",\"user\":" + userJson(name, email) + ",\"data\":" +
                  (d.empty() ? std::string(DEFAULT_DATA) : d[0][0]) + "}");
}

static Response apiRegister(const Request& rq) {
    if (throttled(rq.ip)) return jsonErr(429, "Слишком много попыток. Подождите несколько минут.");
    std::map<std::string, std::string> b;
    if (!parseFlatJson(rq.body, b)) return jsonErr(400, "Некорректный запрос");
    std::string name = trim(b["name"]), email = lower(trim(b["email"])), pw = b["password"];
    if (name.empty()) return jsonErr(400, "Введите имя");
    if (utf8Len(name) > 60) return jsonErr(400, "Имя слишком длинное (до 60 символов)");
    if (!validEmail(email)) return jsonErr(400, "Введите корректный email");
    if (utf8Len(pw) < 8) return jsonErr(400, "Пароль должен быть не короче 8 символов");
    if (pw.size() > 200) return jsonErr(400, "Пароль слишком длинный");
    if (b.count("password2") && b["password2"] != pw) return jsonErr(400, "Пароли не совпадают");

    int code = 0;
    bool ok = db.run("INSERT INTO profiles(name,email,pass_hash) VALUES(?,?,?)", {name, email, hashPassword(pw)}, nullptr, &code);
    if (!ok) {
        noteFail(rq.ip);
        if ((code & 0xFF) == SQLITE_CONSTRAINT) return jsonErr(409, "Пользователь с таким email уже существует");
        return jsonErr(500, "Ошибка базы данных");
    }
    long long uid = db.lastId();
    db.run("INSERT INTO user_finance_data(user_id,data) VALUES(?,?)", {uid, std::string(DEFAULT_DATA)});
    return sessionReply(uid, name, email);
}

static Response apiLogin(const Request& rq) {
    if (throttled(rq.ip)) return jsonErr(429, "Слишком много попыток. Подождите несколько минут.");
    std::map<std::string, std::string> b;
    if (!parseFlatJson(rq.body, b)) return jsonErr(400, "Некорректный запрос");
    std::string email = lower(trim(b["email"])), pw = b["password"];
    if (email.empty() || pw.empty()) return jsonErr(400, "Введите email и пароль");
    if (pw.size() > 200) return jsonErr(401, "Неверный email или пароль");
    std::vector<Row> r;
    db.run("SELECT id,name,pass_hash FROM profiles WHERE email=?", {email}, &r);
    // Без утечки по времени: для несуществующего email считаем хеш впустую.
    static const std::string dummy = hashPassword("dummy-password");
    bool ok = r.empty() ? (verifyPassword(pw, dummy), false) : verifyPassword(pw, r[0][2]);
    if (!ok) { noteFail(rq.ip); return jsonErr(401, "Неверный email или пароль"); }
    noteOk(rq.ip);
    return sessionReply(std::atoll(r[0][0].c_str()), r[0][1], email);
}

static Response apiData(const Request& rq) {
    long long uid;
    if (!authUser(rq, uid)) return jsonErr(401, "Требуется вход");
    std::vector<Row> p, d;
    db.run("SELECT name,email FROM profiles WHERE id=?", {uid}, &p);
    db.run("SELECT data,updated_at FROM user_finance_data WHERE user_id=?", {uid}, &d);
    if (p.empty()) return jsonErr(401, "Требуется вход");
    return jsonOk("{\"user\":" + userJson(p[0][0], p[0][1]) + ",\"data\":" + (d.empty() ? std::string(DEFAULT_DATA) : d[0][0]) +
                  ",\"updated_at\":\"" + (d.empty() ? "" : d[0][1]) + "\"}");
}

static Response apiSync(const Request& rq) {
    long long uid;
    if (!authUser(rq, uid)) return jsonErr(401, "Требуется вход");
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

static Response apiLogout(const Request& rq) {
    long long uid;
    std::string th;
    if (authUser(rq, uid, &th)) db.run("DELETE FROM sessions WHERE token_hash=?", {th});
    return jsonOk("{\"ok\":true}");
}

//Статика
static std::string mimeFor(const std::string& ext) {
    static const std::map<std::string, std::string> m = {
        {".html", "text/html; charset=utf-8"}, {".css", "text/css; charset=utf-8"},
        {".js", "application/javascript; charset=utf-8"}, {".json", "application/json; charset=utf-8"},
        {".svg", "image/svg+xml"}, {".png", "image/png"}, {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"},
        {".ico", "image/x-icon"}, {".txt", "text/plain; charset=utf-8"}, {".webmanifest", "application/manifest+json"}};
    auto it = m.find(lower(ext));
    return it == m.end() ? "application/octet-stream" : it->second;
}

static Response serveStatic(const Request& rq) {
    std::string p = urlDecode(rq.path);
    if (p.find('\0') != std::string::npos || p.find("..") != std::string::npos || p.find('\\') != std::string::npos)
        return jsonErr(400, "Bad path");
    if (p.empty() || p == "/") p = "/index.html";
    std::error_code ec;
    fs::path root = fs::weakly_canonical(cfg.publicDir, ec);
    fs::path full = fs::weakly_canonical(root / p.substr(1), ec);
    if (ec) return jsonErr(404, "Не найдено");
    auto rs = root.string(), fstr = full.string();
    if (fstr.compare(0, rs.size(), rs) != 0) return jsonErr(403, "Доступ запрещён");
    if (!fs::is_regular_file(full, ec)) return jsonErr(404, "Не найдено");
    std::ifstream f(full, std::ios::binary);
    if (!f) return jsonErr(404, "Не найдено");
    std::stringstream ss;
    ss << f.rdbuf();
    Response r;
    r.type = mimeFor(full.extension().string());
    r.body = ss.str();
    r.headers.push_back({"Cache-Control", "no-cache"});
    return r;
}

static Response route(const Request& rq) {
    const std::string& p = rq.path;
    if (p.rfind("/api/", 0) == 0) {
        if (p == "/api/register") return rq.method == "POST" ? apiRegister(rq) : jsonErr(405, "Метод не поддерживается");
        if (p == "/api/login") return rq.method == "POST" ? apiLogin(rq) : jsonErr(405, "Метод не поддерживается");
        if (p == "/api/data") {
            if (rq.method == "GET") return apiData(rq);
            if (rq.method == "PUT" || rq.method == "POST") return apiSync(rq);
            return jsonErr(405, "Метод не поддерживается");
        }
        if (p == "/api/sync") return (rq.method == "POST" || rq.method == "PUT") ? apiSync(rq) : jsonErr(405, "Метод не поддерживается");
        if (p == "/api/logout") return rq.method == "POST" ? apiLogout(rq) : jsonErr(405, "Метод не поддерживается");
        return jsonErr(404, "Не найдено");
    }
    if (rq.method != "GET" && rq.method != "HEAD") return jsonErr(405, "Метод не поддерживается");
    return serveStatic(rq);
}

//Соединения
static std::atomic<int> g_active{0};

static void handleClient(socket_t fd, std::string ip) {
    struct Guard { socket_t fd; ~Guard() { CLOSESOCK(fd); --g_active; } } guard{fd};
    try {
#ifdef _WIN32
        DWORD tv = 15000;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof tv);
#else
        timeval tv{15, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
#endif
        std::string buf;
        char tmp[8192];
        size_t headEnd = std::string::npos;
        while (headEnd == std::string::npos) {
            ssize_t k = recv(fd, tmp, sizeof tmp, 0);
            if (k <= 0) return;
            buf.append(tmp, (size_t)k);
            headEnd = buf.find("\r\n\r\n");
            if (headEnd == std::string::npos && buf.size() > 16384) { writeResponse(fd, jsonErr(413, "Заголовки слишком велики"), false); return; }
        }
        Request rq;
        rq.ip = ip;
        std::istringstream hs(buf.substr(0, headEnd));
        std::string line;
        std::getline(hs, line);
        {
            std::istringstream l(line);
            std::string target, ver;
            l >> rq.method >> target >> ver;
            if (rq.method.empty() || target.empty() || target[0] != '/') { writeResponse(fd, jsonErr(400, "Bad request"), false); return; }
            size_t q = target.find('?');
            rq.path = target.substr(0, q);
            if (q != std::string::npos) rq.query = target.substr(q + 1);
        }
        while (std::getline(hs, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            size_t c = line.find(':');
            if (c == std::string::npos) continue;
            rq.headers[lower(trim(line.substr(0, c)))] = trim(line.substr(c + 1));
        }
        size_t clen = 0;
        auto it = rq.headers.find("content-length");
        if (it != rq.headers.end()) {
            long long v = std::atoll(it->second.c_str());
            if (v < 0 || (size_t)v > cfg.maxBody) { writeResponse(fd, jsonErr(413, "Слишком большой запрос"), false); return; }
            clen = (size_t)v;
        }
        rq.body = buf.substr(headEnd + 4);
        while (rq.body.size() < clen) {
            ssize_t k = recv(fd, tmp, sizeof tmp, 0);
            if (k <= 0) return;
            rq.body.append(tmp, (size_t)k);
            if (rq.body.size() > cfg.maxBody) return;
        }
        rq.body.resize(clen);
        Response r = route(rq);
        writeResponse(fd, r, rq.method == "HEAD");
    } catch (const std::exception& e) {
        std::cerr << "Ошибка запроса: " << e.what() << "\n";
        writeResponse(fd, jsonErr(500, "Внутренняя ошибка сервера"), false);
    }
}

int main() {
    cfg.bind = envOr("KOPILKA_BIND", cfg.bind);
    cfg.port = std::atoi(envOr("PORT", envOr("KOPILKA_PORT", "8080")).c_str());
    cfg.publicDir = envOr("KOPILKA_PUBLIC", cfg.publicDir);
    cfg.dbPath = envOr("KOPILKA_DB", cfg.dbPath);
    cfg.schemaPath = envOr("KOPILKA_SCHEMA", cfg.schemaPath);

#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);   // чтобы русский текст и эмодзи читались в консоли
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#else
    signal(SIGPIPE, SIG_IGN);
#endif
    try {
        db.open(cfg.dbPath, cfg.schemaPath);
    } catch (const std::exception& e) {
        std::cerr << "Ошибка запуска: " << e.what() << "\n";
        return 1;
    }

    socket_t srv = socket(AF_INET, SOCK_STREAM, 0);
    int yes = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, (const char*)&yes, sizeof yes);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)cfg.port);
    if (inet_pton(AF_INET, cfg.bind.c_str(), &addr.sin_addr) != 1) { std::cerr << "Неверный адрес KOPILKA_BIND\n"; return 1; }
    if (BAD_SOCKET(srv)) { std::cerr << "Не удалось создать сокет\n"; return 1; }
    if (bind(srv, (sockaddr*)&addr, sizeof addr) != 0 || listen(srv, 128) != 0) {
        std::cerr << "Не удалось занять " << cfg.bind << ":" << cfg.port << " (порт занят?)\n";
        return 1;
    }
    std::cout << "🐱 Копилка запущена: http://" << cfg.bind << ":" << cfg.port << "  (БД: " << cfg.dbPath << ")" << std::endl;

    for (;;) {
        sockaddr_in ca{};
        socklen_t cl = sizeof ca;
        socket_t c = accept(srv, (sockaddr*)&ca, &cl);
        if (BAD_SOCKET(c)) continue;
        char ipb[INET_ADDRSTRLEN] = "?";
        inet_ntop(AF_INET, &ca.sin_addr, ipb, sizeof ipb);
        if (g_active.load() >= 256) {
            writeResponse(c, jsonErr(503, "Сервер занят"), false);
            CLOSESOCK(c);
            continue;
        }
        ++g_active;
        std::thread(handleClient, c, std::string(ipb)).detach();
    }
}
