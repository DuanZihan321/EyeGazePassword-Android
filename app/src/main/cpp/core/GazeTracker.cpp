#include "GazeTracker.h"
#include "PupilDetector.h"

#include <algorithm>
#include <cmath>

bool GazeTracker::load(const std::string& cascadeDir)
{
    // 人脸级联分类器（OpenCV 自带，训练好的 xml 文件）
    bool okFace = faceCascade_.load(cascadeDir + "/haarcascade_frontalface_alt2.xml");

    // 主眼睛分类器：戴眼镜也能用
    bool okEye = eyeCascade_.load(cascadeDir + "/haarcascade_eye_tree_eyeglasses.xml");

    // 备用分类器：主分类器漏检时用来补第二只眼
    bool okEye2 = eyeCascade2_.load(cascadeDir + "/haarcascade_eye.xml");
    if (!okEye && okEye2) {
        eyeCascade_ = eyeCascade2_;
        okEye = true;
    }
    return okFace && okEye;
}

bool GazeTracker::findPupil(const cv::Mat& gray, const cv::Rect& eyeRoi, cv::Point2f& pupilOut)
{
    return detectPupil(gray, eyeRoi, pupilOut);
}

TrackResult GazeTracker::process(const cv::Mat& frame)
{
    TrackResult res;
    cv::Mat gray;
    cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);
    cv::equalizeHist(gray, gray);

    // ---------- 任务2：人脸检测 ----------
    std::vector<cv::Rect> faces;
    faceCascade_.detectMultiScale(gray, faces, 1.1, 5, 0, cv::Size(80, 80));
    if (faces.empty()) {
        blinkFrames_ = 0;   // 没人脸时不算眨眼，避免转头被当成眨眼
        return res;
    }

    res.faceFound = true;
    res.faceBox = faces[0]; // 只取最大/第一张脸

    // ---------- 任务3：人眼检测 ----------
    // 眼睛一般在人脸的上半部分，缩小搜索范围可以提速+降误检
    cv::Rect upper(res.faceBox.x, res.faceBox.y,
        res.faceBox.width, res.faceBox.height * 55 / 100);
    upper &= cv::Rect(0, 0, gray.cols, gray.rows);

    std::vector<cv::Rect> eyes;
    eyeCascade_.detectMultiScale(gray(upper), eyes, 1.1, 4, 0,
        cv::Size(res.faceBox.width / 14, res.faceBox.height / 16));

    // 主分类器只检到 0~1 只眼睛时，用普通 eye 分类器补检；
    // 只收和已有框不重叠的结果，避免同一只眼被算两次。
    if ((int)eyes.size() < 2 && !eyeCascade2_.empty()) {
        std::vector<cv::Rect> extra;
        eyeCascade2_.detectMultiScale(gray(upper), extra, 1.1, 3, 0,
            cv::Size(res.faceBox.width / 16, res.faceBox.height / 18));
        for (auto& e : extra) {
            bool dup = false;
            for (auto& x : eyes) {
                cv::Rect inter = e & x;
                if (inter.area() > 0.5 * std::min(e.area(), x.area())) {
                    dup = true;
                    break;
                }
            }
            if (!dup) eyes.push_back(e);
            if (eyes.size() >= 2) break;
        }
    }

    for (auto& e : eyes) {
        EyeInfo info;
        info.box = e + cv::Point(upper.x, upper.y);
        info.hasPupil = findPupil(gray, info.box, info.pupil);
        res.eyes.push_back(info);
    }

    // ---------- 任务4：视线估计（简化版） ----------
    // 思路：瞳孔在眼睛框中的相对位置 ≈ 视线方向
    //   pupil 在眼框左侧  -> gaze.x < 0 （看左边）
    //   pupil 在眼框上侧  -> gaze.y < 0 （看上边）
    // 双眼结果取平均，更稳一些
    float gx = 0, gy = 0; int n = 0;
    for (auto& e : res.eyes) {
        if (!e.hasPupil || e.box.width < 8) continue;
        float nx = (e.pupil.x - (e.box.x + e.box.width * 0.5f)) / (e.box.width * 0.5f);
        float ny = (e.pupil.y - (e.box.y + e.box.height * 0.5f)) / (e.box.height * 0.5f);
        gx += nx; gy += ny; ++n;
    }

    // ---------- E4：眨眼检测 ----------
    // 脸还在、眼睛框连续丢失 2~10 帧（约 0.07~0.33s）后又回来，判为一次眨眼。
    // 用"帧数很短"区分眨眼与转头/长时间闭眼；误检最多多一次"确认"。
    if (res.eyes.empty()) {
        if (blinkFrames_ < 100) ++blinkFrames_;
    } else {
        if (blinkFrames_ >= 2 && blinkFrames_ <= 10) res.blink = true;
        blinkFrames_ = 0;
    }

    if (n > 0) {
        framesLostEyes_ = 0;
        res.gazeValid = true;

        cv::Point2f raw(gx / n, gy / n);
        raw.x = std::max(-1.f, std::min(1.f, raw.x));
        raw.y = std::max(-1.f, std::min(1.f, raw.y));

        // 自动量程：逐轴跟踪 min/max 并居中到 0，再映射到 [-1,1]。
        // 有 9 点标定后改用固定量程（useFixedRangeIdentity），不再漂移。
        if (autoRange_) {
            updateRange(raw);
        }
        raw.x = std::max(-1.f, std::min(1.f, (raw.x - midX_) / halfX_ * 0.9f));
        raw.y = std::max(-1.f, std::min(1.f, (raw.y - midY_) / halfY_ * 0.9f));

        // ---------- E4：One Euro 自适应平滑 ----------
        // 替代原来固定 40% 的 EMA：静止时滤波重（压抖动），快速扫视时
        // 随速度自动放松（少拖影），兼顾"稳"和"跟手"。
        double nowSec = cv::getTickCount() / cv::getTickFrequency();
        float dt = (lastProcSec_ > 0.0) ? (float)(nowSec - lastProcSec_) : (1.f / 30.f);
        lastProcSec_ = nowSec;
        dt = std::max(1.f / 240.f, std::min(dt, 0.5f));

        smoothGaze_.x = euroX_.filter(raw.x, dt);
        smoothGaze_.y = euroY_.filter(raw.y, dt);
    }
    else {
        // 眼睛偶尔丢检：短时间保持上次视线，超过 15 帧才慢慢回到中心
        if (++framesLostEyes_ == 16) {
            euroX_.reset();   // 长时间丢检后重新捕获，避免滤波器残留把视线拖回去
            euroY_.reset();
        }
        if (framesLostEyes_ > 15)
            smoothGaze_ *= 0.92f;
    }
    res.gaze = smoothGaze_;
    return res;
}

void GazeTracker::updateRange(const cv::Point2f& raw)
{
    if (!rangeInit_) {
        // 首帧把当前视线设为中点：开机时用户一般正对屏幕，相当于一次隐式对中
        loX_ = hiX_ = raw.x;
        loY_ = hiY_ = raw.y;
        rangeInit_ = true;
    } else {
        const float kMaxStep = 0.04f;    // 单帧最多扩展量，防瞳孔误检把量程打飞
        const float kShrink = 0.0002f;   // 慢回缩：跟姿态漂移，又不会吃掉一次凝视
        if (raw.x < loX_) loX_ = std::max(raw.x, loX_ - kMaxStep);
        if (raw.x > hiX_) hiX_ = std::min(raw.x, hiX_ + kMaxStep);
        if (raw.y < loY_) loY_ = std::max(raw.y, loY_ - kMaxStep);
        if (raw.y > hiY_) hiY_ = std::min(raw.y, hiY_ + kMaxStep);

        loX_ += (raw.x - loX_) * kShrink;
        hiX_ += (raw.x - hiX_) * kShrink;
        loY_ += (raw.y - loY_) * kShrink;
        hiY_ += (raw.y - hiY_) * kShrink;
    }

    // 量程限幅：太小会把噪声放大成满屏，太大又会把三行压成一线
    auto clampRange = [](float& lo, float& hi) {
        float mid = 0.5f * (lo + hi);
        float half = 0.5f * (hi - lo);
        half = std::max(0.03f, std::min(0.80f, half));
        lo = mid - half;
        hi = mid + half;
    };
    clampRange(loX_, hiX_);
    clampRange(loY_, hiY_);

    midX_ = 0.5f * (loX_ + hiX_);
    midY_ = 0.5f * (loY_ + hiY_);
    halfX_ = std::max(0.03f, 0.5f * (hiX_ - loX_));
    halfY_ = std::max(0.03f, 0.5f * (hiY_ - loY_));
}

void GazeTracker::enableAutoRange()
{
    autoRange_ = true;
    rangeInit_ = false;
    midX_ = midY_ = 0.f;
    halfX_ = halfY_ = 0.30f;
    euroX_.reset();
    euroY_.reset();
    smoothGaze_ = { 0.f, 0.f };
    framesLostEyes_ = 0;
    blinkFrames_ = 0;
}

void GazeTracker::useFixedRangeIdentity()
{
    autoRange_ = false;
    midX_ = midY_ = 0.f;
    halfX_ = halfY_ = 1.0f;   // 不拉伸：坐标交给 GazeCalibrator 的查找表来学
    euroX_.reset();
    euroY_.reset();
    smoothGaze_ = { 0.f, 0.f };
    framesLostEyes_ = 0;
    blinkFrames_ = 0;
}