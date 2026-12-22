#pragma once
#include "../App.h"
class AuthController { public: Response registerUser(const Request&); Response login(const Request&); Response logout(const Request&); };
