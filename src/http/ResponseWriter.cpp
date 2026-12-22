#include "App.h"
#include "HttpStatus.h"
#include "utils/JsonUtils.h"
#include <sstream>
const char* statusText(int c) { return statusText(static_cast<HttpStatus>(c)); }
Response jsonErr(int code, const std::string& msg) {
    Response r;
    r.status = code;
    r.body = "{\"error\":\"" + JsonUtils::jsonEscape(msg) + "\"}";
    return r;
}
Response jsonOk(const std::string& body, int code) {
    Response r;
    r.status = code;
    r.body = body;
    return r;
}

bool sendAll(socket_t fd, const char* p, size_t n) {
    while (n) {
        ssize_t k = send(fd, p, n, MSG_NOSIGNAL);
        if (k <= 0) return false;
        p += k; n -= (size_t)k;
    }
    return true;
}

void writeResponse(socket_t fd, const Response& r, bool headOnly) {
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
