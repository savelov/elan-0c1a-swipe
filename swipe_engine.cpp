#include "swipe_engine.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <exception>
#include <mutex>
#include <numeric>
#include <thread>
#include <opencv2/calib3d.hpp>
#include <opencv2/features2d.hpp>
#include <opencv2/imgproc.hpp>

namespace swipe {
namespace {

using cv::Mat;
constexpr int PAD = 24;                 // room for the straightened image
constexpr double READ_MS = 58.5;        // time the sensor needs to read one image, line by line along W
constexpr double JOIN = 0.5;            // neighbouring images must correlate at least this well

// Runs f(0) .. f(n-1) on four threads; the first exception is passed on.
template <class F> void parallel (int n, F f)
{
  std::atomic<int> k { 0 };
  std::exception_ptr err; std::mutex lock;
  std::vector<std::thread> t;
  for (int i = 0; i < 4; i++)
    t.emplace_back ([&] { try { for (int j; (j = k++) < n;) f (j); } catch (...) { std::lock_guard<std::mutex> g (lock); err = std::current_exception (); } });
  for (auto &x : t) x.join ();
  if (err) std::rethrow_exception (err);
}

double freq (int i, int n) { return double (i <= (n - 1) / 2 ? i : i - n) / n; }
int wrapped (int i, int n) { return i <= (n - 1) / 2 ? i : i - n; }

Mat fft (const Mat &x, cv::Size s)
{
  Mat z = Mat::zeros (s, CV_32F), o;
  x.copyTo (z (cv::Rect (0, 0, x.cols, x.rows)));
  cv::dft (z, o, cv::DFT_COMPLEX_OUTPUT);
  return o;
}
Mat ifft (const Mat &x) { Mat o; cv::dft (x, o, cv::DFT_INVERSE | cv::DFT_REAL_OUTPUT | cv::DFT_SCALE); return o; }
Mat mulc (const Mat &a, const Mat &b) { Mat o; cv::mulSpectrums (a, b, o, 0, true); return o; }  // a * conj(b)

// Ridge pattern with even contrast. mask may be empty.
Mat ridge_of (const Mat &im, const Mat &maskf)
{
  cv::Size s (cv::getOptimalDFTSize ((im.cols + 65) / 2) * 2, cv::getOptimalDFTSize (im.rows + 64));
  static std::mutex lock;                 // the filters depend only on the size; single images all share one
  static Mat bp0, lp0;
  Mat bp, lp;
  {
    std::lock_guard<std::mutex> g (lock);
    if (bp0.size () == s) { bp = bp0; lp = lp0; }
  }
  if (bp.empty ())
    {
      bp.create (s, CV_32FC2); lp.create (s, CV_32FC2);
      for (int y = 0; y < s.height; y++)
        for (int x = 0; x < s.width; x++)
          {
            double r = std::hypot (freq (y, s.height), freq (x, s.width));
            float b = std::exp (-std::pow ((r - .11) / .045, 2)), l = std::exp (-std::pow (r / .03, 2));
            bp.at<cv::Vec2f> (y, x) = { b, b };
            lp.at<cv::Vec2f> (y, x) = { l, l };
          }
      if (im.rows == W && im.cols == H)
        { std::lock_guard<std::mutex> g (lock); bp0 = bp; lp0 = lp; }
    }
  cv::Rect roi (0, 0, im.cols, im.rows);
  Mat x = ifft (fft (im, s).mul (bp)) (roi).clone ();
  Mat e = ifft (fft (x.mul (x), s).mul (lp)) (roi).clone ();
  if (!maskf.empty ())
    {
      Mat n = ifft (fft (maskf, s).mul (lp)) (roi).clone ();
      e = e / cv::max (n, .05);
    }
  Mat q;
  cv::sqrt (cv::max (e, 1e-6), q);
  return x / q;
}

Mat cleaned (const std::vector<uint16_t> &px, const std::vector<uint16_t> &bg)
{
  Mat x (W, H, CV_32F);
  for (int i = 0; i < W * H; i++)
    x.ptr<float> ()[i] = std::max (0.f, float (px[i]) - float (bg[i]));
  Mat m;
  cv::reduce (x, m, 0, cv::REDUCE_AVG);
  x -= cv::repeat (m, W, 1);
  cv::reduce (x, m, 1, cv::REDUCE_AVG);
  x -= cv::repeat (m, 1, H);
  return x;
}

struct Move { double score; int dx, dy; };   // dy: along the swipe

Move best_move (const Mat &score, const Mat &n, double none)
{
  double top = none; int r = 0, c = 0;
  for (int y = 0; y < score.rows; y++)
    for (int x = 0; x < score.cols; x++)
      if (score.at<float> (y, x) > top) { top = score.at<float> (y, x); r = y; c = x; }
  return { n.at<float> (r, c), wrapped (r, n.rows), wrapped (c, n.cols) };
}

// How far the finger moved between two images, from the overlap that fits best.
Move move_between (const Mat &a, const Mat &ma, const Mat &b, const Mat &mb, cv::Size s, int lo, int hi, double min_overlap)
{
  Mat A = fft (a.mul (ma), s), MA = fft (ma, s), B = fft (b.mul (mb), s), MB = fft (mb, s);
  Mat c = ifft (mulc (A, B)), ea = ifft (mulc (fft (a.mul (a).mul (ma), s), MB)), eb = ifft (mulc (MA, fft (b.mul (b).mul (mb), s))), o = ifft (mulc (MA, MB));
  Mat n (s, CV_32F), sc (s, CV_32F);
  for (int y = 0; y < s.height; y++)
    for (int x = 0; x < s.width; x++)
      {
        float v = c.at<float> (y, x) / std::sqrt (std::max (1.f, ea.at<float> (y, x) * eb.at<float> (y, x)));
        int dx = wrapped (y, s.height), dy = wrapped (x, s.width);
        float ov = o.at<float> (y, x) / (W * H);
        n.at<float> (y, x) = v;
        sc.at<float> (y, x) = dy >= lo && dy <= hi && std::abs (dx) <= 15 && ov > min_overlap ? v * std::sqrt (std::clamp (ov, 0.f, 1.f)) : -1.f;
      }
  return best_move (sc, n, -1.);
}

// Undo the slant: the finger keeps moving (vx, vy per image read) while the sensor reads line by line.
void straighten (const Mat &q, double vx, double vy, Mat &out, Mat &mask)
{
  Mat mx (W, H + 2 * PAD, CV_32F), my (W, H + 2 * PAD, CV_32F);
  mask.create (W, H + 2 * PAD, CV_32F);
  for (int r = 0; r < W; r++)
    for (int c = 0; c < H + 2 * PAD; c++)
      {
        double t = double (r) / W - .5, sy = c - PAD - vy * t, sx = r - vx * t;
        mx.at<float> (r, c) = sy;
        my.at<float> (r, c) = sx;
        mask.at<float> (r, c) = sy >= 0 && sy <= H - 1 && sx >= 0 && sx <= W - 1;
      }
  cv::remap (q, out, mx, my, cv::INTER_LINEAR);
  out = out.mul (mask);
}

double percentile (std::vector<float> &v, double p)      // v sorted
{
  double k = p * (v.size () - 1);
  size_t i = size_t (k);
  return i + 1 < v.size () ? v[i] + (k - i) * (v[i + 1] - v[i]) : v[i];
}

// Compare strip by strip; each strip may move up to 3 pixels more than its neighbour, because skin stretches.
double follow (const Picture &a, const Picture &b, const Mat &A)
{
  constexpr int SL = 32, RNG = 12, STRIPS = 3;
  const int h = a.ridge.rows, w = a.ridge.cols;
  Mat y, my;
  cv::warpAffine (b.ridge, y, A, { w, h }, cv::INTER_LINEAR | cv::WARP_INVERSE_MAP);
  cv::copyMakeBorder (y, y, RNG, RNG, RNG, RNG, cv::BORDER_CONSTANT);
  cv::warpAffine (b.maskf, my, A, { w, h }, cv::INTER_LINEAR | cv::WARP_INVERSE_MAP);
  auto full = [&] (const Mat &m, int r, int x0, float over) {
    for (int x = x0; x < x0 + SL; x++)
      if (!(m.at<float> (r, x) > over)) return false;
    return true;
  };
  std::vector<std::pair<Mat, double>> S;
  for (int x0 = 0; x0 + SL <= w; x0 += SL)
    {
      S.emplace_back ();
      int n = 0, r0 = -1, r1 = -1;
      for (int r = 0; r < h; r++)
        if (full (a.maskf, r, x0, 0.f)) { if (r0 < 0) r0 = r; r1 = r + 1; n++; }
      if (n < 60) continue;
      int q0 = -1, q1 = -1; n = 0;
      for (int r = r0; r < r1; r++)
        if (full (my, r, x0, .99f)) { if (q0 < 0) q0 = r; q1 = r + 1; n++; }
      if (n < 60) continue;
      Mat s;
      cv::matchTemplate (y (cv::Rect (x0, q0, SL + 2 * RNG, q1 - q0 + 2 * RNG)), a.ridge (cv::Rect (x0, q0, SL, q1 - q0)), s, cv::TM_CCORR_NORMED);
      S.back () = { s, double (q1 - q0) * SL / (W * H) };
    }
  double best = -1;
  static const Mat step = Mat::ones (7, 7, CV_8U);
  for (size_t i = 0; i < S.size ();)
    {
      if (S[i].first.empty ()) { i++; continue; }
      size_t j = i; double wt = 0; Mat M;
      for (; j < S.size () && !S[j].first.empty (); j++)
        {
          Mat s = S[j].first * S[j].second;
          if (M.empty ()) M = s;
          else { Mat d; cv::dilate (M, d, step); M = s + d; }
          wt += S[j].second;
        }
      if (j - i >= STRIPS)
        { double top; cv::minMaxLoc (M, nullptr, &top); best = std::max (best, top / wt); }
      i = j;
    }
  return best;
}

}  // namespace

double signal (const uint16_t *im, const uint16_t *bg)
{
  double m = 0, s = 0; int n = 0;
  for (int i = 0; i < W * H; i += 3, n++) m += double (im[i]) - bg[i];
  m /= n;
  for (int i = 0; i < W * H; i += 3) s += std::abs (double (im[i]) - bg[i] - m);
  return s / n;
}

void derive (Picture &p)
{
  p.mask.convertTo (p.maskf, CV_32F);
  p.area = cv::countNonZero (p.mask) / double (W * H);
  p.ridge = ridge_of (p.im, p.maskf).mul (p.maskf);
  std::vector<float> v;
  for (int r = 0; r < p.im.rows; r++)
    for (int c = 0; c < p.im.cols; c++)
      if (p.mask.at<uint8_t> (r, c)) v.push_back (p.im.at<float> (r, c));
  std::sort (v.begin (), v.end ());
  p.keys.clear (); p.desc.release ();
  if (v.size () < 100) return;
  double lo = percentile (v, .01), hi = percentile (v, .99);
  Mat a (p.im.size (), CV_8U), big, m;
  for (int r = 0; r < a.rows; r++)
    for (int c = 0; c < a.cols; c++)
      a.at<uint8_t> (r, c) = uint8_t (std::clamp ((p.im.at<float> (r, c) - lo) / std::max (hi - lo, 1e-6), 0., 1.) * 255);
  cv::resize (a, big, {}, 2, 2, cv::INTER_CUBIC);
  cv::erode (p.mask, m, Mat::ones (5, 5, CV_8U), { -1, -1 }, 1, cv::BORDER_CONSTANT, cv::Scalar (0));
  cv::resize (m, m, {}, 2, 2, cv::INTER_NEAREST);
  std::vector<cv::KeyPoint> k;
  cv::SIFT::create (0, 3, .01, 20)->detectAndCompute (big, m, k, p.desc);
  for (auto &x : k) p.keys.emplace_back ((x.pt.x - .5f) / 2, (x.pt.y - .5f) / 2);
}

Picture build (const std::vector<uint16_t> &bg, const std::vector<Image> &images)
{
  Picture p;
  const int n = images.size ();
  if (n < 2) return p;
  std::vector<Mat> im (n), P (n);
  std::vector<double> gap;
  const Mat none;
  parallel (n, [&] (int i) { im[i] = cleaned (images[i].px, bg); P[i] = ridge_of (im[i], none); });
  for (int i = 0; i + 1 < n; i++) gap.push_back (images[i + 1].time - images[i].time);
  std::sort (gap.begin (), gap.end ());
  size_t g = gap.size ();
  double median = g % 2 ? gap[g / 2] : (gap[g / 2 - 1] + gap[g / 2]) / 2, scale = median > 0 ? READ_MS / (1000 * median) : 1;

  const Mat ones = Mat::ones (W, H, CV_32F);
  std::vector<Move> r (n - 1);
  parallel (n - 1, [&] (int i) { r[i] = move_between (P[i], ones, P[i + 1], ones, { 128, 256 }, -2, 50, -1); });
  std::vector<Mat> Q (n), M (n), R (n);
  for (int pass = 0; pass < 2; pass++)
    {
      parallel (n, [&] (int i)
        {
          double sx = 0, sy = 0, sw = 0;
          for (int q : { i - 1, i })
            if (q >= 0 && q < int (r.size ()))
              { double w = std::max (r[q].score, .05); sx += w * r[q].dx; sy += w * r[q].dy; sw += w; }
          sx *= scale / sw; sy *= scale / sw;
          straighten (im[i], sx, sy, Q[i], M[i]);
          straighten (P[i], sx, sy, R[i], M[i]);
        });
      parallel (n - 1, [&] (int i) { r[i] = move_between (R[i], M[i], R[i + 1], M[i + 1], { 256, 256 }, -3, 52, .12); });
    }

  // longest stretch of images that join well
  int a = 0, b = 0, start = 0, far = INT_MIN;
  for (int i = 0; i < n; i++)
    if (i == n - 1 || r[i].score < JOIN)
      {
        int d = 0;
        for (int q = start; q < i; q++) d += r[q].dy;
        if (d > far) { far = d; a = start; b = i; }
        start = i + 1;
      }
  std::vector<cv::Point> pos { { 0, 0 } };                 // x: along the swipe, y: sideways
  for (int i = a; i < b; i++) pos.push_back (pos.back () + cv::Point (r[i].dy, r[i].dx));
  cv::Point lo = pos[0], hi = pos[0];
  for (auto &q : pos) { lo = { std::min (lo.x, q.x), std::min (lo.y, q.y) }; hi = { std::max (hi.x, q.x), std::max (hi.y, q.y) }; }
  Mat S = Mat::zeros (hi.y - lo.y + W, hi.x - lo.x + H + 2 * PAD, CV_32F), C = S.clone ();
  for (int i = a; i <= b; i++)
    {
      Mat m8, e; cv::Scalar mean, dev;
      M[i].convertTo (m8, CV_8U);
      cv::copyMakeBorder (m8, m8, 1, 1, 1, 1, cv::BORDER_CONSTANT);
      cv::distanceTransform (m8, e, cv::DIST_L1, 3);
      e = cv::min (e (cv::Rect (1, 1, H + 2 * PAD, W)), 8.);
      e = e.mul (M[i]);
      cv::meanStdDev (im[i], mean, dev);
      cv::Rect at (pos[i - a] - lo, M[i].size ());
      S (at) += e.mul (Q[i]) / std::max (dev[0], 1e-6);
      C (at) += e;
    }
  p.mask = (C > 0) / 255;
  p.im = S / cv::max (C, 1e-6);
  derive (p);
  return p;
}

double match (const Picture &a, const Picture &b)
{
  if (a.desc.rows < 3 || b.desc.rows < 3) return -1;
  std::vector<std::vector<cv::DMatch>> k;
  cv::BFMatcher ().knnMatch (a.desc, b.desc, k, 2);
  std::vector<cv::DMatch> best;                             // one match per learned point, in order of first appearance
  std::vector<int> where (b.desc.rows, -1);
  for (auto &m : k)
    {
      if (m.size () < 2 || !(m[0].distance < .95f * m[1].distance)) continue;
      int &w = where[m[0].trainIdx];
      if (w < 0) { w = best.size (); best.push_back (m[0]); }
      else if (best[w].distance > m[0].distance) best[w] = m[0];
    }
  std::vector<cv::Point2f> X, Y;
  for (auto &m : best) { X.push_back (a.keys[m.queryIdx]); Y.push_back (b.keys[m.trainIdx]); }
  double res = -1;
  for (int t = 0; t < 5 && X.size () >= 3; t++)
    {
      std::vector<uint8_t> in;
      Mat A = cv::estimateAffinePartial2D (X, Y, in, cv::RANSAC, 3., 1000);
      if (A.empty () || std::accumulate (in.begin (), in.end (), 0) < 3) break;
      double c = A.at<double> (0, 0), s = A.at<double> (1, 0), z = std::hypot (c, s);
      if (z > .88 && z < 1.14 && std::abs (std::atan2 (s, c)) <= CV_PI / 4) res = std::max (res, follow (a, b, A));
      std::vector<cv::Point2f> x, y;
      for (size_t i = 0; i < X.size (); i++) if (!in[i]) { x.push_back (X[i]); y.push_back (Y[i]); }
      X.swap (x); Y.swap (y);
    }
  return res;
}

double agreement (std::vector<double> v)
{
  if (v.size () < size_t (AGREE)) return -1;
  std::sort (v.rbegin (), v.rend ());
  return v[AGREE - 1];
}

}
