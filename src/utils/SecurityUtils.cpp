#include "../App.h"
#include "SecurityUtils.h"
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <cstdlib>
#include <sstream>
#include <stdexcept>
std::string toHex(const unsigned char* p, size_t n) {
    const char* d = "0123456789abcdef";
    std::string s;
    s.reserve(n * 2);
    for (size_t i = 0; i < n; ++i) { s += d[p[i] >> 4]; s += d[p[i] & 15]; }
    return s;
}
bool fromHex(const std::string& h, std::vector<unsigned char>& out) {
    if (h.size() % 2) return false;
    out.clear();
    for (size_t i = 0; i < h.size(); i += 2) {
        if (!isxdigit((unsigned char)h[i]) || !isxdigit((unsigned char)h[i + 1])) return false;
        out.push_back((unsigned char)std::stoi(h.substr(i, 2), nullptr, 16));
    }
    return true;
}
std::string sha256hex(const std::string& s) {
    unsigned char md[EVP_MAX_MD_SIZE];
    unsigned int len = 0;
    EVP_Digest(s.data(), s.size(), md, &len, EVP_sha256(), nullptr);
    return toHex(md, len);
}
std::string randomHex(size_t bytes) {
    std::vector<unsigned char> b(bytes);
    if (RAND_bytes(b.data(), (int)bytes) != 1) throw std::runtime_error("RAND_bytes failed");
    return toHex(b.data(), bytes);
}
std::string pbkdf2Hex(const std::string& pw, const std::vector<unsigned char>& salt, int iter) {
    unsigned char out[32];
    PKCS5_PBKDF2_HMAC(pw.c_str(), (int)pw.size(), salt.data(), (int)salt.size(), iter, EVP_sha256(), 32, out);
    return toHex(out, 32);
}
std::string hashPassword(const std::string& pw) {
    std::string saltHex = randomHex(16);
    std::vector<unsigned char> salt;
    fromHex(saltHex, salt);
    return "pbkdf2$" + std::to_string(cfg.pbkdf2Iter) + "$" + saltHex + "$" + pbkdf2Hex(pw, salt, cfg.pbkdf2Iter);
}
bool verifyPassword(const std::string& pw, const std::string& stored) {
    // формат: pbkdf2$iter$salt$hash
    std::vector<std::string> parts;
    std::stringstream ss(stored);
    std::string item;
    while (std::getline(ss, item, '$')) parts.push_back(item);
    if (parts.size() != 4 || parts[0] != "pbkdf2") return false;
    int iter = std::atoi(parts[1].c_str());
    if (iter < 1000 || iter > 5000000) return false;
    std::vector<unsigned char> salt;
    if (!fromHex(parts[2], salt)) return false;
    std::string h = pbkdf2Hex(pw, salt, iter);
    return h.size() == parts[3].size() && CRYPTO_memcmp(h.data(), parts[3].data(), h.size()) == 0;
}

