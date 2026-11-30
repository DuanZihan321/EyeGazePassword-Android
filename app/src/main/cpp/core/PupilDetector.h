#pragma once
#include <opencv2/opencv.hpp>

// [任务3 增强] 在眼睛矩形内检测瞳孔中心。
// 返回 false 表示本帧结果不可信（闭眼、严重反光、眼睛太小等）。
//
// 相比早期版本只做一次 OTSU + 全暗像素质心，这里：
//   1) 同时尝试 OTSU / 均值-方差 / 20% 分位三种阈值，
//      低照度或眼镜反光时不会因为单一阈值失效而整帧丢检；
//   2) 取连通域按"位置靠中间 + 接近圆形 + 面积适中"评分，
//      避免睫毛、眼线、眉毛把质心带跑；
//   3) 连通域都不可信时才退回暗像素质心（并放宽暗区比例）。
bool detectPupil(const cv::Mat& gray, const cv::Rect& eyeRoi, cv::Point2f& pupilOut);
