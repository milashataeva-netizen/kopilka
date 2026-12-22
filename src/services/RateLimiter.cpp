#include "App.h"
#include "RateLimiter.h"
#include <ctime>
namespace {
struct Attempt { int fails = 0; time_t first = 0; };
std::map<std::string, Attempt> g_attempts;
std::mutex g_attMx;
}

bool RateLimiter::isBlocked(const std::string& ip) {
    std::lock_guard<std::mutex> lk(g_attMx);
    auto it = g_attempts.find(ip);
    if (it == g_attempts.end()) return false;
    if (time(nullptr) - it->second.first > 300) { g_attempts.erase(it); return false; }
    return it->second.fails >= 10;
}
void RateLimiter::recordFailure(const std::string& ip) {
    std::lock_guard<std::mutex> lk(g_attMx);
    auto& a = g_attempts[ip];
    if (a.fails == 0 || time(nullptr) - a.first > 300) { a.fails = 0; a.first = time(nullptr); }
    ++a.fails;
    if (g_attempts.size() > 5000) g_attempts.clear();
}
void RateLimiter::reset(const std::string& ip) {
    std::lock_guard<std::mutex> lk(g_attMx);
    g_attempts.erase(ip);
}
