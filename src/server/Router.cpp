#include "Router.h"
#include "Routes.h"
#include "../controllers/StaticController.h"
#include <algorithm>
void Router::add(const std::string& method,const std::string& path,Handler handler){ routes_[{method,path}]=std::move(handler); }
Response Router::dispatch(const Request& request) const {
 auto exact=routes_.find({request.method,request.path});
 if(exact!=routes_.end()) return exact->second(request);
 const bool pathExists=std::any_of(routes_.begin(),routes_.end(),[&](const auto& item){return item.first.second==request.path;});
 if(pathExists) return jsonErr(405,"Метод не поддерживается");
 if(request.path.rfind("/api/",0)==0) return jsonErr(404,"Не найдено");
 if(request.method!="GET" && request.method!="HEAD") return jsonErr(405,"Метод не поддерживается");
 return StaticController{}.serve(request);
}
Router createRouter(){ Router router; registerRoutes(router); return router; }
Response route(const Request& request){ static const Router router=createRouter(); return router.dispatch(request); }
