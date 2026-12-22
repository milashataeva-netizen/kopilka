#pragma once
#include "../App.h"
class RequestParser {
public:
 // Returns false on disconnect or malformed/oversized request; error.status==0 means silent disconnect.
 static bool parse(socket_t socket,const std::string& ip,Request& request,Response& error);
};
