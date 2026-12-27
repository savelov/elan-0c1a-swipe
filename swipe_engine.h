// Builds one picture from the images of a finger swipe, finds its feature points and compares the points of two swipes.
#pragma once
#include <cstddef>
#include <cstdint>
#include <opencv2/core.hpp>
#include <vector>

namespace swipe {

constexpr int W = 144, H = 64;          // sensor: long side, short side (finger moves along the short side)
constexpr double LIMIT = 0.045;         // a learned swipe agrees from this score
constexpr int AGREE = 5;                // number of learned swipes that must agree
constexpr double MIN_AREA = 1.5;        // smallest picture to compare, in sensor areas
constexpr double LEARN_AREA = 3.0;      // smallest picture to learn from
constexpr int LEARN_IMAGES = 11;        // fewer: too fast to learn from

struct Image { std::vector<uint16_t> px; double time; };   // W*H values as sent by the sensor, seconds

struct Picture {
  cv::Mat im;                           // CV_32F, averaged picture; only needed to find the points, never stored
  cv::Mat mask;                         // CV_8U, 0/1: where the finger was seen
  double area = 0;                      // in sensor areas
  std::vector<cv::Point2f> keys;        // feature points,
  std::vector<float> angle;             // their directions in degrees
  cv::Mat desc;                         // and surroundings: CV_32F, 128 whole numbers 0 .. 255 per point
};

Picture build (const std::vector<uint16_t> &background, const std::vector<Image> &images);
void find_points (Picture &p);          // fills area, keys, angle and desc from im and mask
double match (const Picture &probe, const Picture &learned);     // share of points that agree beyond chance; -1: no comparison
double agreement (std::vector<double> scores);                   // AGREE-th best score, -1 if too few
double signal (const uint16_t *image, const uint16_t *background); // finger present: >= 150

}
