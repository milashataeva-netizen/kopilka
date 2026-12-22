#pragma once
#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
using socket_t = SOCKET;
#define CLOSESOCK closesocket
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
#ifdef _MSC_VER
using ssize_t = long long;
#endif
#define BAD_SOCKET(s) ((s) == INVALID_SOCKET)
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>
using socket_t = int;
#define CLOSESOCK close
#define BAD_SOCKET(s) ((s) < 0)
#endif
#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "config/Config.h"
#include "database/Database.h"
#include "http/HttpRequest.h"
#include "http/HttpResponse.h"
namespace fs = std::filesystem;
extern const char* DEFAULT_DATA;
std::string toHex(const unsigned char*,size_t); bool fromHex(const std::string&,std::vector<unsigned char>&);
std::string sha256hex(const std::string&); std::string randomHex(size_t); std::string pbkdf2Hex(const std::string&,const std::vector<unsigned char>&,int);
std::string hashPassword(const std::string&); bool verifyPassword(const std::string&,const std::string&);
std::string urlDecode(const std::string&); std::string lower(std::string); std::string trim(const std::string&); std::string nowIso(); size_t utf8Len(const std::string&);
const char* statusText(int); Response jsonErr(int,const std::string&); Response jsonOk(const std::string&,int=200);
bool sendAll(socket_t,const char*,size_t); void writeResponse(socket_t,const Response&,bool);
std::string userJson(const std::string&,const std::string&);
class AuthController; class FinanceController; class StaticController;
Response route(const Request&);
void configureFromEnv(); int runServer();
