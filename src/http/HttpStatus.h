#pragma once
#include <string>
enum class HttpStatus : int { Ok=200, Created=201, NoContent=204, BadRequest=400, Unauthorized=401, Forbidden=403, NotFound=404, MethodNotAllowed=405, Conflict=409, PayloadTooLarge=413, TooManyRequests=429, InternalServerError=500, ServiceUnavailable=503 };
const char* statusText(HttpStatus status);
