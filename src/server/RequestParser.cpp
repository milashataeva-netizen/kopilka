#include "RequestParser.h"
#include "../utils/HttpUtils.h"
#include <cstdlib>
#include <sstream>
bool RequestParser::parse(socket_t fd,const std::string& ip,Request& rq,Response& error){
 error.status = 0;
 std::string buf; char tmp[8192]; size_t headEnd=std::string::npos;
 while(headEnd==std::string::npos){
  ssize_t k=recv(fd,tmp,sizeof tmp,0); if(k<=0)return false;
  buf.append(tmp,(size_t)k); headEnd=buf.find("\r\n\r\n");
  if(headEnd==std::string::npos&&buf.size()>16384){error=jsonErr(413,"Заголовки слишком велики");return false;}
 }
 rq.ip=ip; std::istringstream hs(buf.substr(0,headEnd)); std::string line; std::getline(hs,line);
 { std::istringstream l(line); std::string target,version; l>>rq.method>>target>>version;
  if(rq.method.empty()||target.empty()||target[0]!='/'){error=jsonErr(400,"Bad request");return false;}
  size_t q=target.find('?');rq.path=target.substr(0,q);if(q!=std::string::npos)rq.query=target.substr(q+1);
 }
 while(std::getline(hs,line)){if(!line.empty()&&line.back()=='\r')line.pop_back();size_t c=line.find(':');if(c==std::string::npos)continue;rq.headers[lower(trim(line.substr(0,c)))]=trim(line.substr(c+1));}
 size_t contentLength=0;auto it=rq.headers.find("content-length");
 if(it!=rq.headers.end()){long long value=std::atoll(it->second.c_str());if(value<0||(size_t)value>cfg.maxBody){error=jsonErr(413,"Слишком большой запрос");return false;}contentLength=(size_t)value;}
 rq.body=buf.substr(headEnd+4);
 while(rq.body.size()<contentLength){ssize_t k=recv(fd,tmp,sizeof tmp,0);if(k<=0)return false;rq.body.append(tmp,(size_t)k);if(rq.body.size()>cfg.maxBody){error=jsonErr(413,"Слишком большой запрос");return false;}}
 rq.body.resize(contentLength);return true;
}
