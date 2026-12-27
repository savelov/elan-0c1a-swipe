// Builds one picture from the images of a finger swipe and compares two such pictures.
// Port of the tested research version (fp-research: swipe_dev.py, skew.py, elastic_final.py, swipe_test3.py).
#pragma once
#include <cstddef>
#include <cstdint>
#include <opencv2/core.hpp>
#include <vector>

namespace swipe {

constexpr int W = 144, H = 64;          // sensor: long side, short side (finger moves along the short side)
constexpr double LIMIT = 0.43;          // a learned swipe agrees from this score
constexpr int AGREE = 7;                // number of learned swipes that must agree
constexpr double MIN_AREA = 1.5;        // smallest picture to compare, in sensor areas
constexpr double LEARN_AREA = 3.0;      // smallest picture to learn from
constexpr int LEARN_IMAGES = 11;        // fewer: too fast to learn from

struct Image { std::vector<uint16_t> px; double time; };   // W*H values as sent by the sensor, seconds

struct Picture {
  cv::Mat im;                           // CV_32F, averaged picture (what is stored)
  cv::Mat mask;                         // CV_8U, 0/1
  double area = 0;                      // in sensor areas
  // derived from im and mask:
  cv::Mat ridge, maskf, desc;
  std::vector<cv::Point2f> keys;
};

Picture build (const std::vector<uint16_t> &background, const std::vector<Image> &images);
void derive (Picture &p);               // fills the derived part, e.g. after loading
double match (const Picture &probe, const Picture &learned);     // -1 .. 1
double agreement (std::vector<double> scores);                   // AGREE-th best score, -1 if too few
double signal (const uint16_t *image, const uint16_t *background); // finger present: >= 150

}
