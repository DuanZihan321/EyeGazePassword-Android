#include "mobile_core.h"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <utility>

namespace {
const int kGridN = 3;
const int kVoteWindow = 5;
const int kVoteMin = 3;
const int kCenterNeed = 30;
const int kCenterTimeout = 180;
}

bool MobileCore::init(const std::string& cascadeDir, const std::string& passwordPath)
{
    std::lock_guard<std::mutex> lock(mutex_);

    bool ok = tracker_.load(cascadeDir);
    ok = gate_.init(passwordPath) && ok;
    ready_ = ok;
    resetInteraction();
    return ready_;
}

void MobileCore::resetInput()
{
    std::lock_guard<std::mutex> lock(mutex_);
    gate_.clear();
    centering_ = false;
    centerSamples_.clear();
    centerFrames_ = 0;
    resetInteraction();
}

void MobileCore::beginCenter()
{
    std::lock_guard<std::mutex> lock(mutex_);
    gate_.clear();
    centering_ = true;
    centerSamples_.clear();
    centerFrames_ = 0;
    resetInteraction();
}

void MobileCore::resetInteraction()
{
    voteHistory_.clear();
    hotCode_ = 0;
    lastPick_ = 0;
    pickFrames_ = 0;
    for (int r = 0; r < kGridN; ++r) {
        for (int c = 0; c < kGridN; ++c) {
            progress_[r][c] = 0;
        }
    }
}

std::string MobileCore::process(cv::Mat& rgba, bool passwordMode)
{
    std::lock_guard<std::mutex> lock(mutex_);

    if (!ready_) {
        return "NOT READY";
    }
    if (rgba.empty() || rgba.type() != CV_8UC4) {
        return "BAD FRAME";
    }

    if (passwordMode != passwordModePrev_) {
        passwordModePrev_ = passwordMode;
        gate_.clear();
        centering_ = false;
        centerSamples_.clear();
        centerFrames_ = 0;
        resetInteraction();
    }

    if (pickFrames_ > 0) {
        --pickFrames_;
        if (pickFrames_ == 0) {
            lastPick_ = 0;
        }
    }

    // 前置摄像头镜像后再检测/显示，和桌面版的自拍视角一致
    cv::flip(rgba, rgba, 1);
    cv::Mat bgr;
    cv::cvtColor(rgba, bgr, cv::COLOR_RGBA2BGR);

    TrackResult tr = tracker_.process(bgr);
    cv::Point2f adjusted(tr.gaze.x - centerOffset_.x,
                         tr.gaze.y - centerOffset_.y);

    int picked = 0;
    if (centering_) {
        ++centerFrames_;
        if (tr.gazeValid) {
            centerSamples_.push_back(tr.gaze);
        }

        if ((int)centerSamples_.size() >= kCenterNeed) {
            centerOffset_ = medianPoint(centerSamples_);
            adjusted = cv::Point2f(tr.gaze.x - centerOffset_.x,
                                   tr.gaze.y - centerOffset_.y);
            centering_ = false;
            centerSamples_.clear();
            centerFrames_ = 0;
        } else if (centerFrames_ > kCenterTimeout) {
            centering_ = false;
            centerSamples_.clear();
            centerFrames_ = 0;
        }
    } else {
        int code = gazeToCell(adjusted);
        int stable = voteCell(code);
        hotCode_ = stable;
        updateDwell(stable, picked);
    }

    if (picked > 0) {
        lastPick_ = picked;
        pickFrames_ = 30;

        if (passwordMode && gate_.state() == 0) {
            gate_.inputDigit((char)('0' + picked));
        }
    }

    if (tr.blink && passwordMode) {
        int state = gate_.state();
        if (state == 1 || state == 2) {
            gate_.clear();
        }
    }

    // 锁定时间到了以后自动解除，和桌面版一致
    if (gate_.state() == 3 && gate_.lockRemainSec() == 0) {
        gate_.clear();
    }

    drawGrid(bgr);
    drawDetection(bgr, tr, adjusted);
    if (centering_) {
        drawCenter(bgr);
    }

    cv::cvtColor(bgr, rgba, cv::COLOR_BGR2RGBA);
    return statusText(passwordMode);
}

int MobileCore::gazeToCell(const cv::Point2f& gaze) const
{
    if (std::fabs(gaze.x) < 0.15f && std::fabs(gaze.y) < 0.15f) {
        return 0;
    }
    int column = gaze.x < -0.35f ? 0 : (gaze.x > 0.35f ? 2 : 1);
    int row = gaze.y < -0.35f ? 0 : (gaze.y > 0.35f ? 2 : 1);
    return row * kGridN + column + 1;
}

int MobileCore::voteCell(int code)
{
    voteHistory_.push_back(code);
    while ((int)voteHistory_.size() > kVoteWindow) {
        voteHistory_.pop_front();
    }

    int counts[10] = { 0 };
    for (int value : voteHistory_) {
        if (value >= 1 && value <= 9) {
            ++counts[value];
        }
    }

    int best = 0;
    int bestCount = 0;
    for (int value = 1; value <= 9; ++value) {
        if (counts[value] > bestCount) {
            bestCount = counts[value];
            best = value;
        }
    }
    return bestCount >= kVoteMin ? best : 0;
}

void MobileCore::updateDwell(int stableCode, int& picked)
{
    for (int r = 0; r < kGridN; ++r) {
        for (int c = 0; c < kGridN; ++c) {
            int code = r * kGridN + c + 1;
            if (code == stableCode) {
                if (progress_[r][c] < dwellFrames_) {
                    ++progress_[r][c];
                }
                if (progress_[r][c] >= dwellFrames_) {
                    picked = code;
                }
            } else if (progress_[r][c] > 0) {
                progress_[r][c] = std::max(0, progress_[r][c] - 2);
            }
        }
    }

    if (picked > 0) {
        for (int r = 0; r < kGridN; ++r) {
            for (int c = 0; c < kGridN; ++c) {
                progress_[r][c] = 0;
            }
        }
    }
}

void MobileCore::drawGrid(cv::Mat& bgr) const
{
    const int gs = std::min(bgr.cols, bgr.rows) * 85 / 100;
    const int x0 = (bgr.cols - gs) / 2;
    const int y0 = (bgr.rows - gs) / 2;
    const int cell = gs / kGridN;

    for (int r = 0; r < kGridN; ++r) {
        for (int c = 0; c < kGridN; ++c) {
            int code = r * kGridN + c + 1;
            bool hot = (code == hotCode_);
            cv::Rect rect(x0 + c * cell, y0 + r * cell, cell, cell);

            cv::Mat roi = bgr(rect);
            cv::Mat layer(roi.size(), CV_8UC3,
                          hot ? cv::Scalar(0, 150, 0) : cv::Scalar(50, 50, 50));
            cv::addWeighted(layer, hot ? 0.55 : 0.40,
                            roi, hot ? 0.45 : 0.60, 0, roi);
            cv::rectangle(bgr, rect,
                          hot ? cv::Scalar(0, 220, 0) : cv::Scalar(90, 90, 90),
                          2);

            int progress = progress_[r][c];
            if (progress > 0) {
                float f = (float)progress / (float)dwellFrames_;
                cv::Rect bar(rect.x + 3, rect.y + 3,
                             (int)((rect.width - 6) * f), 6);
                cv::rectangle(bgr, bar, cv::Scalar(0, 255, 255), cv::FILLED);
            }

            std::string label = std::to_string(code);
            int baseline = 0;
            double scale = std::max(0.8, cell / 110.0);
            int thickness = 3;
            cv::Size ts = cv::getTextSize(label, cv::FONT_HERSHEY_SIMPLEX,
                                          scale, thickness, &baseline);
            cv::Point org(rect.x + (rect.width - ts.width) / 2,
                          rect.y + (rect.height + ts.height) / 2);
            cv::putText(bgr, label, org, cv::FONT_HERSHEY_SIMPLEX, scale,
                        hot ? cv::Scalar(0, 255, 0) : cv::Scalar(230, 230, 230),
                        thickness, cv::LINE_AA);
        }
    }
}

void MobileCore::drawDetection(cv::Mat& bgr, const TrackResult& tr,
                               const cv::Point2f& adjustedGaze) const
{
    if (tr.faceFound) {
        cv::rectangle(bgr, tr.faceBox, cv::Scalar(0, 255, 255), 2);
    }

    for (const auto& eye : tr.eyes) {
        cv::rectangle(bgr, eye.box, cv::Scalar(255, 0, 0), 1);
        if (eye.hasPupil) {
            cv::circle(bgr, eye.pupil, 4, cv::Scalar(0, 0, 255), cv::FILLED);
        }
    }

    cv::Point center(bgr.cols / 2, bgr.rows / 2);
    cv::Point tip = center + cv::Point((int)(adjustedGaze.x * 80),
                                       (int)(adjustedGaze.y * 80));
    cv::Scalar color = tr.gazeValid ? cv::Scalar(0, 255, 0)
                                    : cv::Scalar(128, 128, 128);
    cv::line(bgr, center, tip, color, 2);
    cv::circle(bgr, tip, 6, color, 2);
}

void MobileCore::drawCenter(cv::Mat& bgr) const
{
    cv::Point center(bgr.cols / 2, bgr.rows / 2);
    cv::circle(bgr, center, 42, cv::Scalar(0, 255, 0), 3);
    cv::line(bgr, center + cv::Point(-62, 0), center + cv::Point(62, 0),
             cv::Scalar(0, 255, 0), 2);
    cv::line(bgr, center + cv::Point(0, -62), center + cv::Point(0, 62),
             cv::Scalar(0, 255, 0), 2);
    cv::putText(bgr, "CENTER", center + cv::Point(-42, 76),
                cv::FONT_HERSHEY_SIMPLEX, 0.7, cv::Scalar(0, 255, 0), 2);
}

std::string MobileCore::statusText(bool passwordMode) const
{
    std::ostringstream out;

    if (centering_) {
        out << "CENTER: look at the dot";
        return out.str();
    }

    if (lastPick_ > 0) {
        out << "PICK " << lastPick_ << "   ";
    }

    if (passwordMode) {
        out << "PIN " << pinMask(gate_.entered()) << "   ";
        int state = gate_.state();
        if (state == 1) {
            out << "ACCESS GRANTED";
        } else if (state == 2) {
            out << "WRONG (" << gate_.failedAttempts() << "/3)";
        } else if (state == 3) {
            out << "LOCKED " << gate_.lockRemainSec() << "s";
        } else {
            out << "look at a digit";
        }
    } else {
        out << "GAZE DEMO   cell " << hotCode_;
    }
    return out.str();
}

std::string MobileCore::pinMask(const std::string& entered)
{
    std::string mask;
    int n = std::min((int)entered.size(), PasswordGate::kLen);
    mask.append(n, '*');
    mask.append(PasswordGate::kLen - n, '_');
    return mask;
}

cv::Point2f MobileCore::medianPoint(std::vector<cv::Point2f> values)
{
    if (values.empty()) {
        return cv::Point2f(0.f, 0.f);
    }

    std::sort(values.begin(), values.end(),
              [](const cv::Point2f& a, const cv::Point2f& b) {
                  return a.x < b.x;
              });
    float mx = values[values.size() / 2].x;

    std::sort(values.begin(), values.end(),
              [](const cv::Point2f& a, const cv::Point2f& b) {
                  return a.y < b.y;
              });
    float my = values[values.size() / 2].y;

    return cv::Point2f(mx, my);
}
