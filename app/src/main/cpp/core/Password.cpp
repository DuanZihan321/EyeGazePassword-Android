#include "Password.h"
#include "Sha256.h"

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

// C++17 的 static const 成员如果被 odr-use（例如传给 std::string 构造函数），
// Clang/NDK 链接时需要类外定义；MSVC 有时能直接内联。
const int PasswordGate::kLen;
const int PasswordGate::kMaxFails;
const int PasswordGate::kLockSeconds;

bool PasswordGate::init(const std::string& filePath)
{
    filePath_ = filePath;
    justCreated_ = false;
    buf_.clear();
    state_ = 0;

    if (!load()) {
        // 文件不存在或损坏：损坏的旧文件留一份 .bak，再从默认密码 1234 重建，
        // 保证首次运行/文件被手改坏时程序仍能启动
        std::error_code ec;
        std::filesystem::path p(filePath_);
        if (std::filesystem::exists(p, ec)) {
            std::filesystem::rename(p, filePath_ + ".bak", ec);
        }
        if (!createDefault()) return false;
        justCreated_ = true;
    }

    // 锁定期内重启仍然锁定（防止"重启即解锁"）；冷却结束则清空失败计数
    if (lockRemainSec() > 0) {
        state_ = 3;
    } else if (fails_ >= kMaxFails) {
        fails_ = 0;
        lockUntil_ = 0;
        persist();
    }
    return true;
}

void PasswordGate::inputDigit(char d)
{
    if (state_ == 3) {
        if (lockRemainSec() > 0) return;   // 锁定期间忽略一切输入
        clear();                           // 冷却结束
    }
    if (state_ != 0) return;               // 已有结果，等 clear()
    if (d < '0' || d > '9') return;
    if ((int)buf_.size() >= kLen) return;

    buf_.push_back(d);
    if ((int)buf_.size() < kLen) return;

    if (verify(buf_)) {
        state_ = 1;
        fails_ = 0;
        lockUntil_ = 0;
        persist();
    } else {
        ++fails_;
        if (fails_ >= kMaxFails) {
            lockUntil_ = time(nullptr) + kLockSeconds;
            state_ = 3;
        } else {
            state_ = 2;
        }
        persist();                         // 失败次数/解锁时间落盘
    }
}

void PasswordGate::clear()
{
    buf_.clear();
    if (state_ == 3 && lockRemainSec() > 0) return;  // 锁定中：只清输入

    if (fails_ >= kMaxFails) {             // 冷却已过，重新给 3 次机会
        fails_ = 0;
        lockUntil_ = 0;
    }
    state_ = 0;
}

bool PasswordGate::verify(const std::string& pin) const
{
    return constantTimeEq(hashPin(saltHex_, pin), hashHex_);
}

std::string PasswordGate::hashPin(const std::string& saltHex, const std::string& pin)
{
    return sha256Hex(saltHex + ":" + pin);
}

int PasswordGate::lockRemainSec() const
{
    time_t now = time(nullptr);
    if (lockUntil_ <= now) return 0;
    long long d = (long long)(lockUntil_ - now);
    return d > 3600 ? 3600 : (int)d;       // 防止系统时间被改出离谱倒计时
}

bool PasswordGate::setNewPin(const std::string& pin)
{
    // 九宫格只有 1~9（没有 0），新密码必须限制在同一字符集，
    // 否则键盘设出来的含 0 密码用眼神永远输不进去
    if ((int)pin.size() != kLen) return false;
    for (char ch : pin) {
        if (ch < '1' || ch > '9') return false;
    }

    saltHex_ = randomHex(16);              // 换新盐：同一个密码的哈希也不同
    hashHex_ = hashPin(saltHex_, pin);
    fails_ = 0;
    lockUntil_ = 0;
    state_ = 0;
    buf_.clear();
    return persist();
}

bool PasswordGate::persist() const
{
    std::error_code ec;
    std::filesystem::path p(filePath_);
    if (p.has_parent_path()) {
        std::filesystem::create_directories(p.parent_path(), ec);
    }

    const std::string tmp = filePath_ + ".tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        if (!f) return false;
        f << "v=1\n"
          << "salt=" << saltHex_ << "\n"
          << "hash=" << hashHex_ << "\n"
          << "fails=" << fails_ << "\n"
          << "lock_until=" << (long long)lockUntil_ << "\n";
        if (!f) return false;
    }

    // Windows 上 rename 一般不覆盖已存在文件：先删再改名
    std::filesystem::rename(tmp, filePath_, ec);
    if (ec) {
        ec.clear();
        std::filesystem::remove(filePath_, ec);
        ec.clear();
        std::filesystem::rename(tmp, filePath_, ec);
    }
    return !ec;
}

bool PasswordGate::load()
{
    std::ifstream f(filePath_);
    if (!f) return false;

    std::string salt, hash;
    int fails = 0;
    long long lockUntil = 0;

    std::string line;
    while (std::getline(f, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);

        if (key == "salt") salt = val;
        else if (key == "hash") hash = val;
        else if (key == "fails") fails = std::atoi(val.c_str());
        else if (key == "lock_until") lockUntil = std::atoll(val.c_str());
    }

    auto isHex = [](const std::string& s) {
        if (s.empty()) return false;
        for (char ch : s) {
            if (!std::isxdigit((unsigned char)ch)) return false;
        }
        return true;
    };
    if (salt.size() < 16 || hash.size() != 64) return false;
    if (!isHex(salt) || !isHex(hash)) return false;

    saltHex_ = salt;
    hashHex_ = hash;
    fails_ = fails < 0 ? 0 : fails;
    lockUntil_ = (time_t)lockUntil;
    buf_.clear();
    state_ = 0;
    return true;
}

bool PasswordGate::createDefault()
{
    saltHex_ = randomHex(16);
    hashHex_ = hashPin(saltHex_, "1234");   // 默认演示密码仍是 1234
    fails_ = 0;
    lockUntil_ = 0;
    state_ = 0;
    buf_.clear();
    return persist();
}
