#pragma once
#include <cstddef>
#include <string>

// [E5 密码安全] 轻量 SHA-256（FIPS 180-4），用于密码加盐哈希。
// 自己实现约 100 行，避免课设工程再引入 OpenSSL 之类的外部依赖。
std::string sha256Hex(const std::string& data);

// 生成 n 字节随机数的十六进制串（2n 个字符），用作每份密码独立的盐
std::string randomHex(size_t bytes);

// 常量时间比较：不因第一个不同的字节提前返回，避免按耗时猜哈希
bool constantTimeEq(const std::string& a, const std::string& b);
