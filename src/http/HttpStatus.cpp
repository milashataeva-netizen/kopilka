#include "HttpStatus.h"
const char* statusText(HttpStatus status) {
 switch(status) {
 case HttpStatus::InternalServerError:return "Internal Server Error"; case HttpStatus::Ok:return "OK"; case HttpStatus::Created:return "Created"; case HttpStatus::NoContent:return "No Content";
 case HttpStatus::BadRequest:return "Bad Request"; case HttpStatus::Unauthorized:return "Unauthorized"; case HttpStatus::Forbidden:return "Forbidden";
 case HttpStatus::NotFound:return "Not Found"; case HttpStatus::MethodNotAllowed:return "Method Not Allowed"; case HttpStatus::Conflict:return "Conflict";
 case HttpStatus::PayloadTooLarge:return "Payload Too Large"; case HttpStatus::TooManyRequests:return "Too Many Requests";
 case HttpStatus::ServiceUnavailable:return "Service Unavailable"; default:return "Internal Server Error";
 }
}
