#include "Routes.h"
#include "../controllers/AuthController.h"
#include "../controllers/FinanceController.h"
void registerRoutes(Router& router){
 router.add("POST","/api/register",[](const Request& r){return AuthController{}.registerUser(r);});
 router.add("POST","/api/login",[](const Request& r){return AuthController{}.login(r);});
 router.add("POST","/api/logout",[](const Request& r){return AuthController{}.logout(r);});
 router.add("GET","/api/data",[](const Request& r){return FinanceController{}.getData(r);});
 router.add("POST","/api/data",[](const Request& r){return FinanceController{}.sync(r);});
 router.add("PUT","/api/data",[](const Request& r){return FinanceController{}.sync(r);});
 router.add("POST","/api/sync",[](const Request& r){return FinanceController{}.sync(r);});
 router.add("PUT","/api/sync",[](const Request& r){return FinanceController{}.sync(r);});
}
