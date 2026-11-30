#pragma once
#include <opencv2/opencv.hpp>
#include <vector>

#include "Smoothing.h"

// 单只眼睛的检测结果（相对人脸框的坐标）
struct EyeInfo {
    cv::Rect box;        // 眼睛在整幅图像中的矩形
    cv::Point2f pupil;   // 瞳孔中心（整幅图像坐标）
    bool hasPupil = false;
};

// 一帧的检测结果
struct TrackResult {
    bool faceFound = false;
    cv::Rect faceBox;
    std::vector<EyeInfo> eyes;
    // 视线偏移，范围大约 [-1, 1]，(0,0) 表示看正前方
    cv::Point2f gaze = { 0.f, 0.f };
    // 本帧瞳孔是否真正检出（滤波前的原始测量可用）。标定采样只收这种帧
    bool gazeValid = false;
    // [E4] 本帧是否检测到一次眨眼（眼睛短暂丢失 2~10 帧后又回来）
    bool blink = false;
};

// 【任务2/3/4】人脸检测 + 人眼检测 + 粗略视线估计
// demo 用最简单的暗像素质心法，精度有限，留给大家用光流/landmark等方法改进
class GazeTracker {
public:
    // cascadeDir: haarcascade xml 文件所在目录
    bool load(const std::string& cascadeDir);

    // 输入 BGR 帧，输出检测结果
    TrackResult process(const cv::Mat& frame);

    // [E1] 标定配合：
    //   没有标定表时用自动量程（把实际幅度拉伸到 [-1,1]）；
    //   有标定表时用固定量程（不拉伸），让 9 点标定直接在"近似原始"坐标上建表。
    void enableAutoRange();
    void useFixedRangeIdentity();

private:
    cv::CascadeClassifier faceCascade_;
    cv::CascadeClassifier eyeCascade_;    // 主：haarcascade_eye_tree_eyeglasses
    cv::CascadeClassifier eyeCascade2_;   // 备用：haarcascade_eye（主分类器漏检时补检）

    // 稳定化状态（E4：One Euro 自适应平滑 + 丢眼保持）
    cv::Point2f smoothGaze_{ 0.f, 0.f };   // 平滑后的视线
    int framesLostEyes_ = 0;              // 连续没有有效瞳孔的帧数
    int blinkFrames_ = 0;                 // 连续没检出眼睛的帧数（眨眼检测用）
    OneEuroFilter euroX_, euroY_;         // 两轴的 One Euro 滤波器
    double lastProcSec_ = 0.0;            // 上帧处理时刻，用于真实 dt

    // [E1/E4] 逐轴自适应量程：跟踪 min/max（快扩展、慢回缩），
    // 并把中点当作 0 映射到 [-1,1]。
    // 旧实现只按"幅值"拉伸，瞳孔坐标整体偏上时 y 永远落在负半轴，
    // 结果就是不管怎么上下看都停在最上面一排。这里用中点居中解决偏置。
    bool autoRange_ = true;
    bool rangeInit_ = false;
    float loX_ = 0.f, hiX_ = 0.f, loY_ = 0.f, hiY_ = 0.f;
    float midX_ = 0.f, midY_ = 0.f;
    float halfX_ = 0.30f, halfY_ = 0.30f;
    void updateRange(const cv::Point2f& raw);

    // 在眼睛 ROI 内找瞳孔（暗区质心）
    bool findPupil(const cv::Mat& gray, const cv::Rect& eyeRoi, cv::Point2f& pupilOut);
};
