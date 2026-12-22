#pragma once
#include "../App.h"
class SessionManager { public: static std::string create(long long); static bool authenticate(const Request&,long long&,std::string* = nullptr); };
