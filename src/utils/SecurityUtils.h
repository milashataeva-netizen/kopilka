#pragma once
#include <cstddef>
#include <string>
#include <vector>
std::string toHex(const unsigned char*,size_t); bool fromHex(const std::string&,std::vector<unsigned char>&);
std::string sha256hex(const std::string&); std::string randomHex(size_t); std::string pbkdf2Hex(const std::string&,const std::vector<unsigned char>&,int);
std::string hashPassword(const std::string&); bool verifyPassword(const std::string&,const std::string&);
