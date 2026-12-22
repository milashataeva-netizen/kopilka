#include "AuthService.h"
#include "../utils/SecurityUtils.h"
std::string AuthService::hashPassword(const std::string& password){ return ::hashPassword(password); }
bool AuthService::verifyPassword(const std::string& password,const std::string& stored){ return ::verifyPassword(password,stored); }
