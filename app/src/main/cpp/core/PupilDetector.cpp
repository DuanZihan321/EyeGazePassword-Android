#include "PupilDetector.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

struct Candidate {
    float cx = 0.f;
    float cy = 0.f;
    float score = 0.f;
};

// 收集三种互补的"暗区"二值图：
//   OTSU：正常光照下最稳；
//   均值-0.6σ：对比度偏低时更敏感；
//   20% 分位：低照度/反光导致 OTSU 偏移时兜底。
void buildMasks(const cv::Mat& eye, std::vector<cv::Mat>& masks)
{
    cv::Mat bin;

    cv::threshold(eye, bin, 0, 255, cv::THRESH_BINARY_INV | cv::THRESH_OTSU);
    masks.push_back(bin);

    cv::Scalar mean, sd;
    cv::meanStdDev(eye, mean, sd);
    double thr = mean[0] - 0.6 * std::max(3.0, sd[0]);
    thr = std::max(3.0, std::min(240.0, thr));
    cv::threshold(eye, bin, thr, 255, cv::THRESH_BINARY_INV);
    masks.push_back(bin);

    cv::Mat flat = eye.reshape(1, 1).clone();
    cv::sort(flat, flat, cv::SORT_ASCENDING | cv::SORT_EVERY_ROW);
    int n = (int)flat.total();
    int idx = std::max(0, std::min(n - 1, (int)(n * 0.20)));
    double p20 = (double)flat.at<uchar>(0, idx);
    cv::threshold(eye, bin, p20, 255, cv::THRESH_BINARY_INV);
    masks.push_back(bin);

    // 侧光/阴影下整幅亮度不均，全局阈值容易失效；自适应阈值按局部邻域比较
    int mn = std::min(eye.cols, eye.rows);
    int bs = std::max(9, std::min(31, (mn / 2) | 1));
    if (bs < mn && bs % 2 == 1) {
        cv::adaptiveThreshold(eye, bin, 255, cv::ADAPTIVE_THRESH_GAUSSIAN_C,
            cv::THRESH_BINARY_INV, bs, 6);
        masks.push_back(bin);
    }
}

} // namespace

bool detectPupil(const cv::Mat& gray, const cv::Rect& eyeRoi, cv::Point2f& pupilOut)
{
    cv::Rect roi = eyeRoi & cv::Rect(0, 0, gray.cols, gray.rows);
    if (roi.width < 10 || roi.height < 8) return false;

    // 上眼框常含眉毛/上眼睑，切掉上方 15%；左右保留，避免侧看时把瞳孔裁掉
    cv::Rect inner(roi.x, roi.y + roi.height * 15 / 100,
        roi.width, roi.height * 80 / 100);
    inner &= cv::Rect(0, 0, gray.cols, gray.rows);
    if (inner.width < 8 || inner.height < 6) return false;

    cv::Mat eye = gray(inner).clone();      // clone：不污染整帧
    int ksize = (eye.cols < 40 || eye.rows < 30) ? 3 : 5;
    cv::GaussianBlur(eye, eye, cv::Size(ksize, ksize), 0);

    std::vector<cv::Mat> masks;
    buildMasks(eye, masks);

    const double total = (double)eye.total();
    const int minArea = std::max(6, (int)(total * 0.004));   // 太小的点多为噪声
    const int maxArea = (int)(total * 0.60);                 // 太大是整只眼/阴影
    const float expectX = 0.50f * eye.cols;                  // 瞳孔通常在眼框中上部
    const float expectY = 0.43f * eye.rows;
    const float maxDist = 0.50f * eye.cols;

    Candidate best;

    for (auto& src : masks) {
        cv::Mat m = src.clone();
        int k = (eye.cols < 40 || eye.rows < 30) ? 2 : 3;
        cv::Mat kernel = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(k, k));

        // 去掉横跨大半个眼框的细横线（眼线/上眼睑）：用横向长核开运算
        // 先把这条线提出来，再从暗区里减掉。瞳孔的横向长度远小于该核长，
        // 不会被误删；否则这条线常和虹膜粘在一起，把质心明显往上拉。
        int lineW = std::max(15, (int)(eye.cols * 0.55f));
        cv::Mat lineK = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(lineW, 1));
        cv::Mat lines;
        cv::morphologyEx(m, lines, cv::MORPH_OPEN, lineK);
        if (cv::countNonZero(lines) > 0) {
            cv::subtract(m, lines, m);
        }

        cv::morphologyEx(m, m, cv::MORPH_OPEN, kernel);
        cv::morphologyEx(m, m, cv::MORPH_CLOSE, kernel);

        std::vector<std::vector<cv::Point>> contours;
        cv::findContours(m, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

        for (auto& c : contours) {
            double area = cv::contourArea(c);
            if (area < minArea || area > maxArea) continue;

            cv::Rect br = cv::boundingRect(c);
            if (br.height <= 0) continue;
            float aspect = br.width / (float)br.height;
            if (aspect < 0.30f || aspect > 3.0f) continue;   // 细长条 = 睫毛/眼线/眼镜框

            double per = cv::arcLength(c, true);
            if (per <= 1.0) continue;
            double circularity = 4.0 * CV_PI * area / (per * per);

            cv::Moments mm = cv::moments(c);
            if (mm.m00 <= 1e-3) continue;
            float cx = (float)(mm.m10 / mm.m00);
            float cy = (float)(mm.m01 / mm.m00);

            float dx = cx - expectX;
            float dy = cy - expectY;
            float dist = std::sqrt(dx * dx + dy * dy);
            if (dist > maxDist) continue;

            // 越靠眼框中心、越圆、面积越接近瞳孔大小，得分越高
            float posScore = 1.f - dist / maxDist;
            float circScore = (float)std::min(1.0, std::max(0.0, circularity));
            float areaScore = (float)std::min(1.0, area / (total * 0.06));
            float score = posScore * 0.50f + circScore * 0.35f + areaScore * 0.15f;

            if (score > best.score) {
                best.score = score;
                best.cx = cx;
                best.cy = cy;
            }
        }
    }

    if (best.score >= 0.30f) {
        pupilOut.x = inner.x + best.cx;
        pupilOut.y = inner.y + best.cy;
        return true;
    }

    // 兜底：连通域都不可信时（瞳孔被反光切碎/边缘不清晰），
    // 退回原来的暗像素质心，但放宽暗区比例和面积下限，减少整帧丢检
    cv::Mat bin = masks.front();
    cv::Mat kernel = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(3, 3));
    cv::morphologyEx(bin, bin, cv::MORPH_OPEN, kernel);

    double darkRatio = cv::countNonZero(bin) / total;
    if (darkRatio < 0.005 || darkRatio > 0.78) return false;

    cv::Moments m = cv::moments(bin, true);
    if (m.m00 < std::max(6.0, total * 0.0015)) return false;

    pupilOut.x = inner.x + (float)(m.m10 / m.m00);
    pupilOut.y = inner.y + (float)(m.m01 / m.m00);
    return true;
}
