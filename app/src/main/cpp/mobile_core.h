#pragma once

#include <opencv2/opencv.hpp>

#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include "GazeTracker.h"
#include "Password.h"

// Android 端把桌面 main.cpp 里的“九宫格 + dwell + 密码 + 对中”逻辑
// 放进 C++，帧直接在 native 层画好再交给 JavaCamera2View 显示。
class MobileCore {
public:
    bool init(const std::string& cascadeDir, const std::string& passwordPath);
    void resetInput();
    void beginCenter();

    // rgba: JavaCamera2View 传来的 RGBA Mat（原地修改并显示）
    // 返回给 Android TextView 的状态字符串（ASCII）
    std::string process(cv::Mat& rgba, bool passwordMode);

private:
    int gazeToCell(const cv::Point2f& gaze) const;
    int voteCell(int code);
    void updateDwell(int stableCode, int& picked);
    void resetInteraction();

    void drawGrid(cv::Mat& bgr) const;
    void drawDetection(cv::Mat& bgr, const TrackResult& tr,
                       const cv::Point2f& adjustedGaze) const;
    void drawCenter(cv::Mat& bgr) const;
    std::string statusText(bool passwordMode) const;

    static std::string pinMask(const std::string& entered);
    static cv::Point2f medianPoint(std::vector<cv::Point2f> values);

    GazeTracker tracker_;
    PasswordGate gate_;
    bool ready_ = false;
    bool passwordModePrev_ = false;

    int dwellFrames_ = 25;
    int progress_[3][3] = {};
    int hotCode_ = 0;
    std::deque<int> voteHistory_;

    cv::Point2f centerOffset_{0.f, 0.f};
    bool centering_ = false;
    std::vector<cv::Point2f> centerSamples_;
    int centerFrames_ = 0;

    int lastPick_ = 0;
    int pickFrames_ = 0;

    mutable std::mutex mutex_;
};
