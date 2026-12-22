#include "Database.h"
#include <fstream>
#include <sstream>
#include <stdexcept>
Database db;
Database::~Database(){ if(h) sqlite3_close(h); }
void Database::open(const std::string& path,const std::string& schemaFile){
 if(h) throw std::runtime_error("База данных уже открыта");
 if(sqlite3_open(path.c_str(),&h)!=SQLITE_OK){std::string message=h?sqlite3_errmsg(h):"неизвестная ошибка";if(h){sqlite3_close(h);h=nullptr;}throw std::runtime_error("Не удалось открыть БД: "+path+": "+message);}
 sqlite3_busy_timeout(h,5000); std::ifstream f(schemaFile); if(!f){sqlite3_close(h);h=nullptr;throw std::runtime_error("Не найден файл схемы: "+schemaFile+" (запускайте из корня проекта)");}
 std::stringstream ss;ss<<f.rdbuf();char* err=nullptr;
 sqlite3_exec(h,"PRAGMA journal_mode=WAL; PRAGMA foreign_keys=ON; PRAGMA synchronous=NORMAL;",nullptr,nullptr,nullptr);
 if(sqlite3_exec(h,ss.str().c_str(),nullptr,nullptr,&err)!=SQLITE_OK){std::string e=err?err:"?";sqlite3_free(err);sqlite3_close(h);h=nullptr;throw std::runtime_error("Ошибка схемы: "+e);}
}
bool Database::run(const std::string& sql,const std::vector<Param>& params,std::vector<Row>* rows,int* code){
 std::lock_guard<std::mutex> lk(m); if(!h){if(code)*code=SQLITE_MISUSE;return false;}
 sqlite3_exec(h,"PRAGMA foreign_keys=ON;",nullptr,nullptr,nullptr);sqlite3_stmt* st=nullptr;int rc=sqlite3_prepare_v2(h,sql.c_str(),-1,&st,nullptr);if(rc!=SQLITE_OK){if(code)*code=rc;return false;}
 for(size_t i=0;i<params.size();++i){if(auto value=std::get_if<std::string>(&params[i]))rc=sqlite3_bind_text(st,(int)i+1,value->c_str(),(int)value->size(),SQLITE_TRANSIENT);else rc=sqlite3_bind_int64(st,(int)i+1,std::get<long long>(params[i]));if(rc!=SQLITE_OK){sqlite3_finalize(st);if(code)*code=rc;return false;}}
 while((rc=sqlite3_step(st))==SQLITE_ROW){if(rows){Row r;int nc=sqlite3_column_count(st);for(int c=0;c<nc;++c){const unsigned char*t=sqlite3_column_text(st,c);r.emplace_back(t?(const char*)t:"");}rows->push_back(std::move(r));}}
 sqlite3_finalize(st);if(code)*code=rc;return rc==SQLITE_DONE;
}
long long Database::lastId(){std::lock_guard<std::mutex>lk(m);return h?sqlite3_last_insert_rowid(h):0;}
