/* libfprint plug-in for the ELAN 04f3:0c1a sensor (144x64) used as a swipe sensor.
 * The images of a swipe are joined into one picture on the computer; its feature points are compared with 25 learned swipes.
 * Commands are those of libfprint's own elan driver. LGPL-2.1-or-later. */
#define FP_COMPONENT "elan_swipe"
#include <drivers_api.h>
#include <gusb.h>
#include <stdio.h>
#include <string.h>
#include "swipe_bridge.h"

/* numbers only, never image data; for try.sh diagnose */
#define INFO(...) G_STMT_START { if (g_getenv ("ELAN_SWIPE_INFO")) g_printerr (__VA_ARGS__); } G_STMT_END

#define EP_OUT 0x01
#define EP_CMD_IN 0x83
#define EP_IMG_IN 0x82
#define IMAGE_BYTES (SWIPE_PIXELS * 2)
#define MAX_IMAGES 80
#define STAGES 25
#define CMD_TIMEOUT 5000

struct _FpiDeviceElanSwipe
{
  FpDevice   parent;
  GPtrArray *learned;                   /* enrolment so far */
#ifdef ELAN_SWIPE_REPLAY
  FILE      *replay;
#endif
};
G_DECLARE_FINAL_TYPE (FpiDeviceElanSwipe, fpi_device_elan_swipe, FPI, DEVICE_ELAN_SWIPE, FpDevice)
G_DEFINE_TYPE (FpiDeviceElanSwipe, fpi_device_elan_swipe, FP_TYPE_DEVICE)

typedef struct
{
  guint16 background[SWIPE_PIXELS];
  guint16 images[MAX_IMAGES][SWIPE_PIXELS];
  double  times[MAX_IMAGES];
  int     n;
} Swipe;

typedef struct                          /* one scan, done in a worker thread */
{
  GPtrArray    *prints;                 /* GVariant of each print to compare with; NULL when enrolling */
  SwipePicture *picture;                /* result */
  gboolean      too_fast;
  int           match;                  /* index in prints, or -1 */
} Scan;

static void
scan_free (Scan *s)
{
  g_clear_pointer (&s->prints, g_ptr_array_unref);
  g_clear_pointer (&s->picture, swipe_free);
  g_free (s);
}

/* ---- sensor, called from the worker thread ---- */

#ifndef ELAN_SWIPE_REPLAY
static gboolean
command (FpDevice *dev, guint8 a, guint8 b, guint8 ep, void *reply, gsize len, guint timeout, GCancellable *cancel, GError **error)
{
  GUsbDevice *usb = fpi_device_get_usb_device (dev);
  guint8 cmd[2] = { a, b };
  gsize got = 0;

  if (!g_usb_device_bulk_transfer (usb, EP_OUT, cmd, 2, &got, CMD_TIMEOUT, NULL, error))
    return FALSE;
  if (!len)
    return TRUE;
  if (!g_usb_device_bulk_transfer (usb, ep, reply, len, &got, timeout, cancel, error))
    return FALSE;
  if (got != len)
    {
      g_propagate_error (error, fpi_device_error_new_msg (FP_DEVICE_ERROR_PROTO, "Short answer: %zu of %zu bytes", got, len));
      return FALSE;
    }
  return TRUE;
}

static gboolean
read_image (FpDevice *dev, guint16 *image, GError **error)
{
  return command (dev, 0x00, 0x09, EP_IMG_IN, image, IMAGE_BYTES, CMD_TIMEOUT, NULL, error);
}

/* Image of the empty sensor; the sensor's own mean tells whether it really was empty. */
static gboolean
read_background (FpDevice *dev, guint16 *bg, GCancellable *cancel, GError **error)
{
  for (int attempt = 0; attempt < 4; attempt++)
    {
      guint8 m[2], status;
      guint64 sum = 0;
      gboolean seen = FALSE;

      if (!read_image (dev, bg, error) || !command (dev, 0x40, 0x24, EP_CMD_IN, m, 2, CMD_TIMEOUT, NULL, error))
        return FALSE;
      for (int i = 0; i < SWIPE_PIXELS; i++)
        sum += bg[i];
      INFO ("\n    empty image: mean %d, sensor says %d", (int) (sum / SWIPE_PIXELS), m[0] * 0xff + m[1]);
      if (ABS ((int) (sum / SWIPE_PIXELS) - (m[0] * 0xff + m[1])) <= 500)
        return TRUE;
      for (int i = 0; i < 40; i++)
        {
          if (g_cancellable_set_error_if_cancelled (cancel, error) ||
              !command (dev, 0x40, 0x23, EP_CMD_IN, &status, 1, CMD_TIMEOUT, NULL, error))
            return FALSE;
          if (status == 1)
            seen = TRUE;
          else if (status == 3 && seen)
            break;
          g_usleep (50 * 1000);
        }
    }
  INFO ("\n    calibration unsure");
  fp_dbg ("calibration unsure");
  return read_image (dev, bg, error);
}

static gboolean
finger_on (gpointer dev)
{
  fpi_device_report_finger_status_changes (dev, FP_FINGER_STATUS_PRESENT, FP_FINGER_STATUS_NONE);
  return G_SOURCE_REMOVE;
}

#endif

static gboolean
capture (FpDevice *dev, Swipe *s, GCancellable *cancel, GError **error)
{
#ifdef ELAN_SWIPE_REPLAY
  FpiDeviceElanSwipe *self = FPI_DEVICE_ELAN_SWIPE (dev);
  int head[3];
  gboolean good = fread (head, 4, 3, self->replay) == 3 && head[2] <= MAX_IMAGES && fread (s->background, IMAGE_BYTES, 1, self->replay) == 1;

  s->n = 0;
  for (int i = 0; good && i < head[2]; i++, s->n++)
    good = fread (&s->times[i], 8, 1, self->replay) == 1 && fread (s->images[i], IMAGE_BYTES, 1, self->replay) == 1;
  if (!good)
    g_propagate_error (error, fpi_device_error_new_msg (FP_DEVICE_ERROR_GENERAL, "end of recording"));
  return good;
#else
  guint8 answer = 0;
  gboolean good;

  s->n = 0;
  for (int attempt = 0; attempt < 4; attempt++)
    {
      good = read_background (dev, s->background, cancel, error) &&
             command (dev, 0x40, 0x31, 0, NULL, 0, 0, NULL, error) &&
             command (dev, 0x40, 0x3f, EP_CMD_IN, &answer, 1, 0, cancel, error);    /* waits for the finger */
      if (!good || answer == 0x55)
        break;
      INFO ("\n    finger answer 0x%02x, starting the sensor again", answer);
      command (dev, 0x00, 0x0b, 0, NULL, 0, 0, NULL, NULL);
      g_usleep (100 * 1000);
    }
  if (good && answer != 0x55)
    {
      g_propagate_error (error, fpi_device_error_new_msg (FP_DEVICE_ERROR_PROTO, "Unexpected finger answer 0x%02x", answer));
      good = FALSE;
    }
  if (good)
    g_main_context_invoke_full (NULL, G_PRIORITY_DEFAULT, finger_on, g_object_ref (dev), g_object_unref);
  double last = 0, top = 0;
  while (good && s->n < MAX_IMAGES)
    {
      s->times[s->n] = g_get_monotonic_time () / 1e6;
      good = read_image (dev, s->images[s->n], error);
      if (good)
        {
          last = swipe_signal (s->images[s->n], s->background);
          top = MAX (top, last);
        }
      if (good && last < SWIPE_FINGER_SIGNAL)
        break;                          /* finger has left */
      if (good)
        s->n++;
    }
  if (good)
    {
      double noise = 0, sum = 0;        /* noise: mean difference between neighbouring pixels of the empty image */
      for (int i = 1; i < SWIPE_PIXELS; i++)
        {
          noise += ABS ((int) s->background[i] - s->background[i - 1]);
          sum += s->background[i];
        }
      INFO ("\n    %d images in %.2f s, finger signal up to %.0f, after leaving %.0f, empty image %.0f roughness %.1f\n    ", s->n,
            s->n ? s->times[s->n - 1] - s->times[0] : 0, top, last, sum / SWIPE_PIXELS, noise / SWIPE_PIXELS);
    }
  command (dev, 0x00, 0x0b, 0, NULL, 0, 0, NULL, NULL);                         /* always stop the sensor */
  return good;
#endif
}

static gpointer
load_prints (gpointer data)
{
  GPtrArray *in = data, *out = g_ptr_array_new ();

  for (guint i = 0; i < in->len; i++)
    g_ptr_array_add (out, swipe_load (in->pdata[i]));
  return out;
}

static void
scan_thread (GTask *task, gpointer dev, gpointer data, GCancellable *cancel)
{
  Scan *scan = data;
  g_autofree Swipe *s = g_new0 (Swipe, 1);
  GThread *loader = scan->prints ? g_thread_new ("elan-swipe-load", load_prints, scan->prints) : NULL;
  GError *error = NULL;
  gint64 t0, t1;
  double best = -1;

  gboolean good = capture (dev, s, cancel, &error);
  g_autoptr(GPtrArray) learned = loader ? g_thread_join (loader) : NULL;

  t0 = g_get_monotonic_time ();
  scan->match = -1;
  if (good)
    {
      if (s->n >= 3)
        scan->picture = swipe_build (s->background, s->images[0], s->times, s->n);
      scan->too_fast = loader ? !swipe_usable (scan->picture) : !swipe_learnable (scan->picture, s->n);
      t1 = g_get_monotonic_time ();
      INFO ("picture %.1f sensor areas ", swipe_area (scan->picture));
      for (guint i = 0; learned && !scan->too_fast && i < learned->len && (scan->match < 0 || g_getenv ("ELAN_SWIPE_INFO")); i++)
        {
          double score = -1;
          if (swipe_matches (scan->picture, learned->pdata[i], &score))
            scan->match = scan->match < 0 ? (int) i : scan->match;
          double area = 0;
          GPtrArray *l = learned->pdata[i];
          for (guint j = 0; l && j < l->len; j++)
            area += swipe_area (l->pdata[j]) / l->len;
          INFO ("\n    saved finger %u (%u pictures, mean %.1f areas): score %.3f (needs %.3f) ", i + 1, l ? l->len : 0, area, score, swipe_limit ());
          fp_dbg ("print %u: score %.3f", i, score);
          best = MAX (best, score);
        }
      fp_dbg ("%d images, usable %d, picture %d ms, compare %d ms", s->n, !scan->too_fast, (int) ((t1 - t0) / 1000), (int) ((g_get_monotonic_time () - t1) / 1000));
      /* say in the log why a finger was refused; numbers only */
      if (loader && scan->too_fast)
        g_message ("swipe too short or too fast: %d images, %.1f sensor areas", s->n, swipe_area (scan->picture));
      else if (loader && scan->match < 0)
        g_message ("finger not recognised: score %.3f, needs %.3f (%d images, %.1f sensor areas)", best, swipe_limit (), s->n, swipe_area (scan->picture));
    }
  else if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
    g_message ("no scan: %s", error ? error->message : "unknown error");
  explicit_bzero (s, sizeof *s);
  for (guint i = 0; learned && i < learned->len; i++)
    if (learned->pdata[i])
      g_ptr_array_unref (learned->pdata[i]);

  if (good)
    g_task_return_boolean (task, TRUE);
  else
    g_task_return_error (task, error);
}

/* ---- libfprint side, main thread ---- */

static void scan_done (GObject *obj, GAsyncResult *res, gpointer user_data);

static void
start_scan (FpDevice *dev, GPtrArray *prints)
{
  Scan *scan = g_new0 (Scan, 1);
  g_autoptr(GTask) task = g_task_new (dev, fpi_device_get_cancellable (dev), scan_done, NULL);

  scan->prints = prints;
  g_task_set_task_data (task, scan, (GDestroyNotify) scan_free);
  g_task_set_check_cancellable (task, FALSE);
  fpi_device_report_finger_status_changes (dev, FP_FINGER_STATUS_NEEDED, FP_FINGER_STATUS_PRESENT);
  g_task_run_in_thread (task, scan_thread);
}

static void
enroll_done (FpDevice *dev, Scan *scan, GError *error)
{
  FpiDeviceElanSwipe *self = FPI_DEVICE_ELAN_SWIPE (dev);
  FpPrint *print = NULL;

  if (!error && !scan->too_fast)
    g_ptr_array_add (self->learned, g_steal_pointer (&scan->picture));
  if (!error)
    {
      fpi_device_enroll_progress (dev, self->learned->len, NULL, scan->too_fast ? fpi_device_retry_new (FP_DEVICE_RETRY_TOO_FAST) : NULL);
      if (self->learned->len < STAGES)
        {
          start_scan (dev, NULL);
          return;
        }
      fpi_device_get_enroll_data (dev, &print);
      fpi_print_set_type (print, FPI_PRINT_RAW);
      fpi_print_set_device_stored (print, FALSE);
      g_object_set (print, "fpi-data", swipe_store (self->learned), NULL);
      g_object_ref (print);
    }
  g_clear_pointer (&self->learned, g_ptr_array_unref);
  fpi_device_enroll_complete (dev, print, error);
}

static void
scan_done (GObject *obj, GAsyncResult *res, gpointer user_data)
{
  FpDevice *dev = FP_DEVICE (obj);
  Scan *scan = g_task_get_task_data (G_TASK (res));
  FpiDeviceAction action = fpi_device_get_current_action (dev);
  GError *error = NULL, *retry = NULL;

  g_task_propagate_boolean (G_TASK (res), &error);
  fpi_device_report_finger_status_changes (dev, FP_FINGER_STATUS_NONE, FP_FINGER_STATUS_PRESENT | FP_FINGER_STATUS_NEEDED);
  if (action == FPI_DEVICE_ACTION_ENROLL)
    {
      enroll_done (dev, scan, error);
      return;
    }
  if (!error && scan->too_fast)
    retry = fpi_device_retry_new (FP_DEVICE_RETRY_TOO_FAST);
  if (action == FPI_DEVICE_ACTION_VERIFY)
    {
      if (!error)
        fpi_device_verify_report (dev, retry ? FPI_MATCH_ERROR : scan->match >= 0 ? FPI_MATCH_SUCCESS : FPI_MATCH_FAIL, NULL, retry);
      fpi_device_verify_complete (dev, error);
    }
  else
    {
      GPtrArray *prints = NULL;
      fpi_device_get_identify_data (dev, &prints);
      if (!error)
        fpi_device_identify_report (dev, scan->match >= 0 ? g_ptr_array_index (prints, scan->match) : NULL, NULL, retry);
      fpi_device_identify_complete (dev, error);
    }
}

static void
add_print (GPtrArray *list, FpPrint *print)
{
  GVariant *data = NULL;

  g_object_get (print, "fpi-data", &data, NULL);
  g_ptr_array_add (list, data ? data : g_variant_ref_sink (g_variant_new_boolean (FALSE)));
}

static void
dev_enroll (FpDevice *dev)
{
  FpiDeviceElanSwipe *self = FPI_DEVICE_ELAN_SWIPE (dev);

  g_clear_pointer (&self->learned, g_ptr_array_unref);
  self->learned = g_ptr_array_new_with_free_func ((GDestroyNotify) swipe_free);
  start_scan (dev, NULL);
}

static void
dev_verify (FpDevice *dev)
{
  GPtrArray *list = g_ptr_array_new_with_free_func ((GDestroyNotify) g_variant_unref);
  FpPrint *print = NULL;

  fpi_device_get_verify_data (dev, &print);
  add_print (list, print);
  start_scan (dev, list);
}

static void
dev_identify (FpDevice *dev)
{
  GPtrArray *list = g_ptr_array_new_with_free_func ((GDestroyNotify) g_variant_unref), *prints = NULL;

  fpi_device_get_identify_data (dev, &prints);
  for (guint i = 0; i < prints->len; i++)
    add_print (list, prints->pdata[i]);
  start_scan (dev, list);
}

static void
dev_open (FpDevice *dev)
{
  GError *error = NULL;
#ifdef ELAN_SWIPE_REPLAY
  FpiDeviceElanSwipe *self = FPI_DEVICE_ELAN_SWIPE (dev);
  int n;
  self->replay = fopen (fpi_device_get_virtual_env (dev), "rb");
  if (!self->replay || fread (&n, 4, 1, self->replay) != 1)
    error = fpi_device_error_new (FP_DEVICE_ERROR_GENERAL);
#else
  guint8 dim[4] = { 0 };
  if (g_usb_device_claim_interface (fpi_device_get_usb_device (dev), 0, 0, &error) &&
      command (dev, 0x00, 0x0c, EP_CMD_IN, dim, 4, CMD_TIMEOUT, NULL, &error) && (dim[0] != 64 || dim[2] != 144))
    error = fpi_device_error_new_msg (FP_DEVICE_ERROR_NOT_SUPPORTED, "Sensor is %dx%d, not 144x64", dim[2], dim[0]);
  if (error)
    g_usb_device_release_interface (fpi_device_get_usb_device (dev), 0, 0, NULL);
#endif
  fpi_device_open_complete (dev, error);
}

static void
dev_close (FpDevice *dev)
{
  FpiDeviceElanSwipe *self = FPI_DEVICE_ELAN_SWIPE (dev);
  GError *error = NULL;

  g_clear_pointer (&self->learned, g_ptr_array_unref);
#ifdef ELAN_SWIPE_REPLAY
  g_clear_pointer (&self->replay, fclose);
#else
  g_usb_device_release_interface (fpi_device_get_usb_device (dev), 0, 0, &error);
#endif
  fpi_device_close_complete (dev, error);
}

static void
fpi_device_elan_swipe_init (FpiDeviceElanSwipe *self)
{
}

static const FpIdEntry ids[] = {
#ifdef ELAN_SWIPE_REPLAY
  { .virtual_envvar = "ELAN_SWIPE_REPLAY" },
#else
  { .vid = 0x04f3, .pid = 0x0c1a },
#endif
  { .vid = 0, .pid = 0 },
};

static void
fpi_device_elan_swipe_class_init (FpiDeviceElanSwipeClass *klass)
{
  FpDeviceClass *cls = FP_DEVICE_CLASS (klass);

  cls->id = "elan_swipe";
  cls->full_name = "ELAN swipe sensor (joined pictures)";
#ifdef ELAN_SWIPE_REPLAY
  cls->type = FP_DEVICE_TYPE_VIRTUAL;
#else
  cls->type = FP_DEVICE_TYPE_USB;
#endif
  cls->id_table = ids;
  cls->nr_enroll_stages = STAGES;
  cls->scan_type = FP_SCAN_TYPE_SWIPE;
  cls->temp_hot_seconds = 10 * 60;      /* enrolment alone takes several minutes */
  cls->temp_cold_seconds = 5 * 60;
  cls->open = dev_open;
  cls->close = dev_close;
  cls->enroll = dev_enroll;
  cls->verify = dev_verify;
  cls->identify = dev_identify;
}

G_MODULE_EXPORT GType fpi_tod_shared_driver_get_type (void);
GType
fpi_tod_shared_driver_get_type (void)
{
  return fpi_device_elan_swipe_get_type ();
}
