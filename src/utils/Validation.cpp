#include "Validation.h"
#include <cctype>
bool Validation::validEmail(const std::string& e) {
    if (e.size() < 5 || e.size() > 254) return false;
    size_t at = e.find('@');
    if (at == std::string::npos || at == 0 || at != e.rfind('@')) return false;
    size_t dot = e.find('.', at);
    if (dot == std::string::npos || dot == at + 1 || dot + 1 >= e.size()) return false;
    for (unsigned char c : e) if (isspace(c) || c < 0x20) return false;
    return true;

}
