#pragma once
#include "../App.h"
class RateLimiter { public: static bool isBlocked(const std::string&); static void recordFailure(const std::string&); static void reset(const std::string&); };
