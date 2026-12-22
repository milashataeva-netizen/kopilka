#include "utils/JsonUtils.h"
#include "utils/Validation.h"
#include "http/HttpStatus.h"
#include <iostream>
#include <map>
#include <string>

namespace {
int failures = 0;
void check(bool condition, const char* name) {
    if (condition) std::cout << "[OK] " << name << '\n';
    else { std::cout << "[FAIL] " << name << '\n'; ++failures; }
}
}
int main() {
    std::map<std::string, std::string> values;
    check(JsonUtils::parseFlatJson(R"({"email":"a@b.com","active":true,"count":12})", values), "valid flat JSON");
    check(values.size() == 3 && values["email"] == "a@b.com", "JSON values parsed");
    check(!JsonUtils::parseFlatJson(R"({"email":})", values), "missing JSON value rejected");
    check(!JsonUtils::parseFlatJson(R"({"x":1,})", values), "trailing comma rejected");
    check(!JsonUtils::parseFlatJson(R"({"x":1,"x":2})", values), "duplicate key rejected");
    check(!JsonUtils::parseFlatJson(R"({"x":1} garbage)", values), "trailing data rejected");
    check(!JsonUtils::parseFlatJson("not json", values), "non-JSON input rejected");
    check(JsonUtils::jsonEscape("a\"b\nc") == "a\\\"b\\nc", "JSON escaping");

    check(Validation::validEmail("student@example.com"), "valid email accepted");
    check(!Validation::validEmail("studentexample.com"), "email without @ rejected");
    check(!Validation::validEmail("@example.com"), "email without local part rejected");
    check(!Validation::validEmail("student@localhost"), "email without domain dot rejected");
    check(!Validation::validEmail("student @example.com"), "email with whitespace rejected");

    check(std::string(statusText(HttpStatus::Ok)) == "OK", "HTTP 200 status text");
    check(std::string(statusText(HttpStatus::NotFound)) == "Not Found", "HTTP 404 status text");
    check(std::string(statusText(HttpStatus::InternalServerError)) == "Internal Server Error", "HTTP 500 status text");
    check(std::string(statusText(static_cast<HttpStatus>(418))) == "Internal Server Error", "unknown HTTP status fallback");

    std::cout << "\nTests failed: " << failures << '\n';
    return failures == 0 ? 0 : 1;
}
