#pragma once
#include <string>
class AuthService { public: static std::string hashPassword(const std::string&); static bool verifyPassword(const std::string&,const std::string&); };
