#include "swipe_bridge.h"
#include "swipe_engine.h"
#include <algorithm>
#include <atomic>
#include <thread>

static_assert (SWIPE_PIXELS == swipe::W * swipe::H);
struct _SwipePicture { swipe::Picture p; };

namespace {
// Version 2 stores feature points, version 1 stored the pictures. Version 1 can still be read.
constexpr guint32 VERSION = 2;
#define FORMAT "(ua(uuaya(qqq)ay))"     // version, for each swipe: rows, columns, mask, points (x, y, direction), descriptors
#define FORMAT_1 "(ua(uuayay))"
constexpr double SCALE_1 = 1000;
constexpr float PLACE = 16, TURN = 128; // units per pixel and per degree
constexpr int DESC = 128;
constexpr guint MAX_SIDE = 4095, MAX_PICTURES = 100, MAX_POINTS = 20000;
struct Point { guint16 x, y, turn; };

template <class F> void each (size_t n, F f)
{
  std::atomic<size_t> k { 0 };
  std::atomic<bool> failed { false };
  std::vector<std::thread> t;
  for (int i = 0; i < 4; i++)
    t.emplace_back ([&] { try { for (size_t j; (j = k++) < n;) f (j); } catch (...) { failed = true; } });
  for (auto &x : t) x.join ();
  if (failed) throw std::runtime_error ("matching failed");
}
}

double swipe_signal (const guint16 *im, const guint16 *bg) { return swipe::signal (im, bg); }

SwipePicture *swipe_build (const guint16 *bg, const guint16 *px, const double *times, int n)
{
  try
    {
      std::vector<swipe::Image> im;
      for (int i = 0; i < n; i++)
        im.push_back ({ { px + i * SWIPE_PIXELS, px + (i + 1) * SWIPE_PIXELS }, times[i] });
      auto p = new SwipePicture { swipe::build ({ bg, bg + SWIPE_PIXELS }, im) };
      p->p.im.release ();               // only the points are needed from here on
      return p;
    }
  catch (...) { return nullptr; }
}

gboolean swipe_usable (const SwipePicture *p) { return p && p->p.area >= swipe::MIN_AREA; }
double swipe_area (const SwipePicture *p) { return p ? p->p.area : 0; }
gboolean swipe_learnable (const SwipePicture *p, int images) { return p && images >= swipe::LEARN_IMAGES && p->p.area >= swipe::LEARN_AREA; }
void swipe_free (SwipePicture *p) { delete p; }

GVariant *swipe_store (GPtrArray *a)
{
  GVariantBuilder b;
  g_variant_builder_init (&b, G_VARIANT_TYPE ("a(uuaya(qqq)ay)"));
  for (guint i = 0; i < a->len; i++)
    {
      const swipe::Picture &p = static_cast<SwipePicture *> (a->pdata[i])->p;
      const int rows = p.mask.rows, cols = p.mask.cols;
      std::vector<guint8> mask ((size_t (rows) * cols + 7) / 8), desc (p.keys.size () * DESC);
      std::vector<Point> points;
      for (int r = 0, k = 0; r < rows; r++)
        for (int c = 0; c < cols; c++, k++)
          if (p.mask.at<uint8_t> (r, c)) mask[k / 8] |= 1 << (k % 8);
      auto whole = [] (float x) { return guint16 (std::clamp (std::lround (x), 0L, 65535L)); };
      for (size_t k = 0; k < p.keys.size (); k++)
        {
          points.push_back ({ whole (p.keys[k].x * PLACE), whole (p.keys[k].y * PLACE), whole (p.angle[k] * TURN) });
          for (int d = 0; d < DESC; d++) desc[k * DESC + d] = guint8 (p.desc.at<float> (k, d));
        }
      g_variant_builder_add (&b, "(uu@ay@a(qqq)@ay)", guint32 (rows), guint32 (cols),
                             g_variant_new_fixed_array (G_VARIANT_TYPE_BYTE, mask.data (), mask.size (), 1),
                             g_variant_new_fixed_array (G_VARIANT_TYPE ("(qqq)"), points.data (), points.size (), sizeof (Point)),
                             g_variant_new_fixed_array (G_VARIANT_TYPE_BYTE, desc.data (), desc.size (), 1));
    }
  return g_variant_new (FORMAT, VERSION, &b);
}

namespace {
bool read_mask (swipe::Picture &p, guint32 rows, guint32 cols, GVariant *v)
{
  gsize n;
  auto bits = static_cast<const guint8 *> (g_variant_get_fixed_array (v, &n, 1));
  if (rows < swipe::W || cols < swipe::H || rows > MAX_SIDE || cols > MAX_SIDE || n != (gsize (rows) * cols + 7) / 8) return false;
  p.mask.create (rows, cols, CV_8U);
  for (guint r = 0, k = 0; r < rows; r++)
    for (guint c = 0; c < cols; c++, k++) p.mask.at<uint8_t> (r, c) = bits[k / 8] >> (k % 8) & 1;
  p.area = cv::countNonZero (p.mask) / double (swipe::W * swipe::H);
  return true;
}

bool read_points (swipe::Picture &p, GVariant *item)
{
  guint32 rows, cols; GVariant *m, *k, *d; gsize nk, nd;
  g_variant_get (item, "(uu@ay@a(qqq)@ay)", &rows, &cols, &m, &k, &d);
  auto points = static_cast<const Point *> (g_variant_get_fixed_array (k, &nk, sizeof (Point)));
  auto desc = static_cast<const guint8 *> (g_variant_get_fixed_array (d, &nd, 1));
  bool good = nk <= MAX_POINTS && nd == nk * DESC && read_mask (p, rows, cols, m);
  if (good && nk)
    {
      p.desc.create (nk, DESC, CV_32F);
      for (gsize i = 0; i < nk; i++)
        {
          p.keys.emplace_back (points[i].x / PLACE, points[i].y / PLACE);
          p.angle.push_back (points[i].turn / TURN);
          for (int j = 0; j < DESC; j++) p.desc.at<float> (i, j) = desc[i * DESC + j];
        }
    }
  g_variant_unref (m); g_variant_unref (k); g_variant_unref (d);
  return good;
}

bool read_picture (swipe::Picture &p, GVariant *item)       // version 1
{
  guint32 rows, cols; GVariant *a, *m; gsize n;
  g_variant_get (item, "(uu@ay@ay)", &rows, &cols, &a, &m);
  auto im = static_cast<const guint8 *> (g_variant_get_fixed_array (a, &n, 1));
  bool good = read_mask (p, rows, cols, m) && n == gsize (rows) * cols * 2;
  if (good)
    {
      p.im.create (rows, cols, CV_32F);
      for (guint r = 0, k = 0; r < rows; r++)
        for (guint c = 0; c < cols; c++, k++) p.im.at<float> (r, c) = gint16 (im[2 * k] | im[2 * k + 1] << 8) / SCALE_1;
      swipe::find_points (p);
      p.im.release ();
    }
  g_variant_unref (a); g_variant_unref (m);
  return good;
}
}

GPtrArray *swipe_load (GVariant *data)
{
  if (!data) return nullptr;
  const bool points = g_variant_is_of_type (data, G_VARIANT_TYPE (FORMAT));
  if (!points && !g_variant_is_of_type (data, G_VARIANT_TYPE (FORMAT_1))) return nullptr;
  guint32 version;
  g_variant_get_child (data, 0, "u", &version);
  GVariant *list = g_variant_get_child_value (data, 1);
  const size_t n = g_variant_n_children (list);
  GPtrArray *out = nullptr;
  if (version == (points ? VERSION : 1) && n >= size_t (swipe::AGREE) && n <= MAX_PICTURES)
    try
      {
        std::vector<swipe::Picture> v (n);
        std::atomic<bool> good { true };
        each (n, [&] (size_t i) {
          GVariant *item = g_variant_get_child_value (list, i);
          if (!(points ? read_points (v[i], item) : read_picture (v[i], item))) good = false;
          g_variant_unref (item);
        });
        if (good)
          {
            out = g_ptr_array_new_with_free_func (reinterpret_cast<GDestroyNotify> (swipe_free));
            for (auto &p : v) g_ptr_array_add (out, new SwipePicture { std::move (p) });
          }
      }
    catch (...) { if (out) g_ptr_array_unref (out); out = nullptr; }
  g_variant_unref (list);
  return out;
}

double swipe_limit (void) { return swipe::LIMIT; }

gboolean swipe_matches (const SwipePicture *probe, GPtrArray *learned, double *score)
{
  *score = -1;
  if (!swipe_usable (probe) || !learned) return FALSE;
  try
    {
      std::vector<double> v (learned->len, -1);
      std::atomic<int> agree { 0 };
      each (v.size (), [&] (size_t i) {
        if (agree >= swipe::AGREE) return;            // enough: the remaining ones can't change the answer
        v[i] = swipe::match (probe->p, static_cast<SwipePicture *> (learned->pdata[i])->p);
        if (v[i] >= swipe::LIMIT) agree++;
      });
      *score = swipe::agreement (v);
      return *score >= swipe::LIMIT;
    }
  catch (...) { *score = -1; return FALSE; }
}
