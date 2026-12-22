#include "../App.h"
#include "StaticController.h"
#include "../utils/HttpUtils.h"
#include <algorithm>
#include <fstream>
#include <sstream>
std::string mimeFor(const std::string& ext) {
    static const std::map<std::string, std::string> m = {
        {".html", "text/html; charset=utf-8"}, {".css", "text/css; charset=utf-8"},
        {".js", "application/javascript; charset=utf-8"}, {".json", "application/json; charset=utf-8"},
        {".svg", "image/svg+xml"}, {".png", "image/png"}, {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"},
        {".ico", "image/x-icon"}, {".txt", "text/plain; charset=utf-8"}, {".webmanifest", "application/manifest+json"}};
    auto it = m.find(lower(ext));
    return it == m.end() ? "application/octet-stream" : it->second;
}

Response StaticController::serve(const Request& rq) {
    std::string p = urlDecode(rq.path);
    if (p.find('\0') != std::string::npos || p.find("..") != std::string::npos || p.find('\\') != std::string::npos)
        return jsonErr(400, "Bad path");
    if (p.empty() || p == "/") p = "/index.html";
    std::error_code ec;
    fs::path root = fs::weakly_canonical(cfg.publicDir, ec);
    fs::path full = fs::weakly_canonical(root / p.substr(1), ec);
    if (ec) return jsonErr(404, "Не найдено");
    const fs::path relative = full.lexically_relative(root);
    if (relative.empty() || relative.is_absolute() ||
        (*relative.begin() == ".."))
        return jsonErr(403, "Доступ запрещён");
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
