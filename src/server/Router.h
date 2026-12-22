#pragma once
#include "../App.h"
#include <functional>
class Router {
public:
 using Handler = std::function<Response(const Request&)>;
 void add(const std::string& method,const std::string& path,Handler handler);
 Response dispatch(const Request& request) const;
private:
 std::map<std::pair<std::string,std::string>,Handler> routes_;
};
Router createRouter();
