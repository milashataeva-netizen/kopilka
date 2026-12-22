#include "../App.h"
#include "DateUtils.h"
#include <ctime>
std::string nowIso() {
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
