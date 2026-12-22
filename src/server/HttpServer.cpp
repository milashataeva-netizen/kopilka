#include "App.h"
#include "RequestParser.h"
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <thread>
namespace { std::atomic<int> g_active{0};
void handleClient(socket_t fd, std::string ip) {
    struct Guard { socket_t fd; ~Guard() { CLOSESOCK(fd); --g_active; } } guard{fd};
    try {
#ifdef _WIN32
        DWORD tv = 15000;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof tv);
#else
        timeval tv{15, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
#endif
        Request rq; Response parseError;
        if (!RequestParser::parse(fd, ip, rq, parseError)) {
            if (parseError.status != 0) writeResponse(fd, parseError, false);
            return;
        }
        Response r = route(rq);
        writeResponse(fd, r, rq.method == "HEAD");
    } catch (const std::exception& e) {
        std::cerr << "Ошибка запроса: " << e.what() << "\n";
        writeResponse(fd, jsonErr(500, "Внутренняя ошибка сервера"), false);
    }
}
}

int runServer(){
#ifdef _WIN32
 SetConsoleOutputCP(CP_UTF8); WSADATA wsa; if(WSAStartup(MAKEWORD(2,2),&wsa)!=0){std::cerr<<"Не удалось инициализировать Winsock\n";return 1;}
#else
 signal(SIGPIPE,SIG_IGN);
#endif
 try{db.open(cfg.dbPath,cfg.schemaPath);}catch(const std::exception&e){std::cerr<<"Ошибка запуска: "<<e.what()<<"\n";return 1;}
 socket_t srv=socket(AF_INET,SOCK_STREAM,0); if(BAD_SOCKET(srv)){std::cerr<<"Не удалось создать сокет\n";return 1;}
 int yes=1;setsockopt(srv,SOL_SOCKET,SO_REUSEADDR,(const char*)&yes,sizeof yes);sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_port=htons((uint16_t)cfg.port);
 if(inet_pton(AF_INET,cfg.bind.c_str(),&addr.sin_addr)!=1){std::cerr<<"Неверный адрес KOPILKA_BIND\n";CLOSESOCK(srv);return 1;}
 if(bind(srv,(sockaddr*)&addr,sizeof addr)!=0||listen(srv,128)!=0){std::cerr<<"Не удалось занять "<<cfg.bind<<":"<<cfg.port<<" (порт занят?)\n";CLOSESOCK(srv);return 1;}
 std::cout<<"🐱 Копилка запущена: http://"<<cfg.bind<<":"<<cfg.port<<"  (БД: "<<cfg.dbPath<<")"<<std::endl;
 for(;;){sockaddr_in ca{};socklen_t cl=sizeof ca;socket_t c=accept(srv,(sockaddr*)&ca,&cl);if(BAD_SOCKET(c))continue;char ipb[INET_ADDRSTRLEN]="?";inet_ntop(AF_INET,&ca.sin_addr,ipb,sizeof ipb);
 if(g_active.load()>=256){writeResponse(c,jsonErr(503,"Сервер занят"),false);CLOSESOCK(c);continue;}++g_active;std::thread(handleClient,c,std::string(ipb)).detach();}
}
