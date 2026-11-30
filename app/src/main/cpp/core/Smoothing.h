#pragma once
#include <algorithm>
#include <cmath>

// [E4 交互防抖] One Euro 滤波器（一维）
// 固定系数的指数滑动平均（EMA）只能在"稳定"和"跟手"之间二选一：
//   系数大 -> 抖动少，但视线快速移动时拖影明显；
//   系数小 -> 跟手，但静止时十字会一直抖。
// One Euro 的做法是让截止频率随"速度"变化：
//   静止时截止频率低（重平滑压抖动），快速扫视时截止频率自动抬高（少拖影）。
class OneEuroFilter {
public:
    OneEuroFilter() = default;
    OneEuroFilter(float minCutoff, float beta, float dCutoff = 1.0f)
        : minCutoff_(minCutoff), beta_(beta), dCutoff_(dCutoff) {}

    void reset() { inited_ = false; }

    // x: 本次测量值；dt: 距上次的秒数
    float filter(float x, float dt)
    {
        if (!(dt > 0.f)) dt = 1.f / 30.f;
        if (!inited_) {
            inited_ = true;
            prev_ = x;
            dPrev_ = 0.f;
            return x;
        }

        float dx = (x - prev_) / dt;                                   // 原始速度
        float edx = dPrev_ + alpha(dCutoff_, dt) * (dx - dPrev_);      // 速度做低通
        dPrev_ = edx;

        float cutoff = minCutoff_ + beta_ * std::fabs(edx);            // 速度越大，截止频率越高
        float a = alpha(cutoff, dt);
        prev_ = prev_ + a * (x - prev_);
        return prev_;
    }

private:
    static float alpha(float cutoff, float dt)
    {
        float tau = 1.f / (2.f * 3.1415926f * std::max(0.01f, cutoff));
        return 1.f / (1.f + tau / dt);
    }

    float minCutoff_ = 1.0f;   // Hz：静止时的平滑强度，越小越稳、越迟钝
    float beta_ = 0.25f;       // 速度自适应强度：越大越跟手
    float dCutoff_ = 1.0f;     // 速度估计自身的低通截止频率
    float prev_ = 0.f;
    float dPrev_ = 0.f;
    bool inited_ = false;
};
