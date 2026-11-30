#pragma once
#include <ctime>
#include <string>

// [任务5 + E5 密码安全]
// demo 原来把密码硬编码在内存里（"1234"），直接看源码就能拿到。
// 现在改成：
//   1) 密码文件持久化：data/password.cfg，只存 salt 和 SHA-256(salt:pin)；
//   2) 每次改密码重新生成随机盐，同样的密码也得到不同的哈希；
//   3) 连续错误 3 次锁定 30 秒，失败次数/解锁时间写入文件，重启也绕不过；
//   4) 支持修改密码（见 setNewPin）。
class PasswordGate {
public:
    static const int kLen = 4;           // 固定 4 位密码
    static const int kMaxFails = 3;      // 连续错误次数达到 3 次就锁定
    static const int kLockSeconds = 30;  // 锁定时长（秒）

    // 加载密码文件；文件不存在则用默认密码 1234 创建，文件损坏则备份后重建
    bool init(const std::string& filePath);

    // 追加一位数字（0-9），满了自动校验
    void inputDigit(char d);
    // 清空当前输入；锁定期内调用只清输入，状态保持锁定
    void clear();

    // 0=输入中 1=正确 2=错误 3=锁定
    int state() const { return state_; }
    const std::string& entered() const { return buf_; }

    int failedAttempts() const { return fails_; }
    int lockRemainSec() const;           // 锁定剩余秒数，0 表示未锁定

    // 修改密码：校验 4 位数字后重新加盐、写文件，并解除锁定
    bool setNewPin(const std::string& pin);

    const std::string& filePath() const { return filePath_; }
    bool justCreated() const { return justCreated_; }   // 本次 init 是否新建了密码文件

private:
    bool verify(const std::string& pin) const;
    bool persist() const;                // 原子写回（先写 .tmp 再改名）
    bool load();
    bool createDefault();                // 默认密码 1234
    static std::string hashPin(const std::string& saltHex, const std::string& pin);

    std::string filePath_;
    std::string saltHex_;
    std::string hashHex_;
    std::string buf_;
    int fails_ = 0;
    time_t lockUntil_ = 0;
    int state_ = 0;
    bool justCreated_ = false;
};
