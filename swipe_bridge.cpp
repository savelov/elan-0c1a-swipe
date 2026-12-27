#include "swipe_bridge.h"
#include "swipe_engine.h"
#include <algorithm>
#include <atomic>
#include <thread>

static_assert (SWIPE_PIXELS == swipe::W * swipe::H);
struct _SwipePicture { swipe::Picture p; };

namespace {
constexpr guint32 VERSION = 1;
constexpr double SCALE = 1000;          // stored as 16-bit integers
constexpr guint MAX_SIDE = 4096, MAX_PICTURES = 100;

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
      return new SwipePicture { swipe::build ({ bg, bg + SWIPE_PIXELS }, im) };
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
  g_variant_builder_init (&b, G_VARIANT_TYPE ("a(uuayay)"));
  for (guint i = 0; i < a->len; i++)
    {
      const swipe::Picture &p = static_cast<SwipePicture *> (a->pdata[i])->p;
      const int rows = p.im.rows, cols = p.im.cols;
      std::vector<guint8> im (size_t (rows) * cols * 2), mask ((size_t (rows) * cols + 7) / 8);
      for (int r = 0, k = 0; r < rows; r++)
        for (int c = 0; c < cols; c++, k++)
          {
            guint16 v = guint16 (gint16 (std::clamp (std::lround (p.im.at<float> (r, c) * SCALE), -32767L, 32767L)));
            im[2 * k] = v & 0xff; im[2 * k + 1] = v >> 8;
            if (p.mask.at<uint8_t> (r, c)) mask[k / 8] |= 1 << (k % 8);
          }
      g_variant_builder_add (&b, "(uu@ay@ay)", guint32 (rows), guint32 (cols),
                             g_variant_new_fixed_array (G_VARIANT_TYPE_BYTE, im.data (), im.size (), 1),
                             g_variant_new_fixed_array (G_VARIANT_TYPE_BYTE, mask.data (), mask.size (), 1));
    }
  return g_variant_new ("(ua(uuayay))", VERSION, &b);
}

GPtrArray *swipe_load (GVariant *data)
{
  if (!data || !g_variant_is_of_type (data, G_VARIANT_TYPE ("(ua(uuayay))"))) return nullptr;
  guint32 version;
  g_variant_get_child (data, 0, "u", &version);
  GVariant *list = g_variant_get_child_value (data, 1);
  const size_t n = g_variant_n_children (list);
  GPtrArray *out = nullptr;
  if (version == VERSION && n >= size_t (swipe::AGREE) && n <= MAX_PICTURES)
    try
      {
        std::vector<swipe::Picture> v (n);
        bool good = true;
        for (size_t i = 0; i < n && good; i++)
          {
            guint32 rows, cols; GVariant *a, *b; gsize na, nb;
            g_variant_get_child (list, i, "(uu@ay@ay)", &rows, &cols, &a, &b);
            auto im = static_cast<const guint8 *> (g_variant_get_fixed_array (a, &na, 1)), mask = static_cast<const guint8 *> (g_variant_get_fixed_array (b, &nb, 1));
            good = rows >= swipe::W && cols >= swipe::H && rows <= MAX_SIDE && cols <= MAX_SIDE && na == gsize (rows) * cols * 2 && nb == (gsize (rows) * cols + 7) / 8;
            if (good)
              {
                v[i].im.create (rows, cols, CV_32F); v[i].mask.create (rows, cols, CV_8U);
                for (guint r = 0, k = 0; r < rows; r++)
                  for (guint c = 0; c < cols; c++, k++)
                    {
                      v[i].im.at<float> (r, c) = gint16 (im[2 * k] | im[2 * k + 1] << 8) / SCALE;
                      v[i].mask.at<uint8_t> (r, c) = mask[k / 8] >> (k % 8) & 1;
                    }
              }
            g_variant_unref (a); g_variant_unref (b);
          }
        if (good)
          {
            each (n, [&] (size_t i) { swipe::derive (v[i]); });
            out = g_ptr_array_new_with_free_func (reinterpret_cast<GDestroyNotify> (swipe_free));
            for (auto &p : v) g_ptr_array_add (out, new SwipePicture { std::move (p) });
          }
      }
    catch (...) { if (out) g_ptr_array_unref (out); out = nullptr; }
  g_variant_unref (list);
  return out;
}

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
