/* Try the plug-in through libfprint without fprintd. fptool enroll|verify FILE [times [FILE2]] ; with FILE2 each swipe is compared with both. FILE holds fingerprint pictures (made with mode 0600) */
#include <fprint.h>
#include <glib/gstdio.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static void
progress (FpDevice *d, gint n, FpPrint *p, gpointer u, GError *e)
{
  g_print ("  %d/%d %s\n", n, fp_device_get_nr_enroll_stages (d), e ? e->message : "ok");
}

int
main (int argc, char **argv)
{
  g_autoptr(GError) e = NULL;
  if (argc == 5 && !strcmp (argv[1], "import"))   /* import FILE OUT USER: as the right index finger of USER, in fprintd's format */
    {
      g_autofree gchar *in = NULL; g_autofree guchar *out = NULL; gsize n;
      g_autoptr(FpPrint) q = NULL;
      if (!g_file_get_contents (argv[2], &in, &n, &e) || !(q = fp_print_deserialize ((guchar *) in, n, &e)))
        { g_printerr ("load: %s\n", e->message); return 1; }
      g_autoptr(GDate) day = g_date_new ();
      g_date_set_time_t (day, time (NULL));
      fp_print_set_username (q, argv[4]);
      fp_print_set_finger (q, FP_FINGER_RIGHT_INDEX);
      fp_print_set_enroll_date (q, day);
      if (!fp_print_serialize (q, &out, &n, &e))
        { g_printerr ("store: %s\n", e->message); return 1; }
      int o = open (argv[3], O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
      if (o < 0 || write (o, out, n) != (gssize) n || close (o))
        { g_printerr ("cannot write %s\n", argv[3]); return 1; }
      return 0;
    }
  if (argc < 3 || (strcmp (argv[1], "enroll") && strcmp (argv[1], "verify")))
    { g_printerr ("fptool enroll|verify FILE [times]\n"); return 2; }
  g_autoptr(FpContext) ctx = fp_context_new ();
  GPtrArray *devs = fp_context_get_devices (ctx);
  FpDevice *d = NULL;
  for (guint i = 0; devs && i < devs->len; i++)
    if (!strcmp (fp_device_get_driver (devs->pdata[i]), "elan_swipe"))
      d = devs->pdata[i];
  if (!d)
    { g_printerr ("plug-in or sensor not found\n"); return 1; }
  g_print ("%s\n", fp_device_get_name (d));
  if (!fp_device_open_sync (d, NULL, &e))
    { g_printerr ("open: %s\n", e->message); return 1; }

  if (!strcmp (argv[1], "enroll"))
    {
      g_autofree guchar *buf = NULL; gsize len;
      g_print ("Swipe the same finger %d times, 0.7 to 0.9 seconds each.\n", fp_device_get_nr_enroll_stages (d));
      g_autoptr(FpPrint) p = fp_device_enroll_sync (d, fp_print_new (d), NULL, progress, NULL, &e);
      if (!p || !fp_print_serialize (p, &buf, &len, &e))
        { g_printerr ("enroll: %s\n", e->message); return 1; }
      int fd = open (argv[2], O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
      if (fd < 0 || write (fd, buf, len) != (gssize) len || close (fd))
        { g_printerr ("cannot write %s (it must not exist yet)\n", argv[2]); return 1; }
      g_print ("Saved, %zu kB.\n", len / 1024);
    }
  else
    {
      g_autofree gchar *buf = NULL; gsize len; int yes = 0, no = 0, again = 0, times = argc > 3 ? atoi (argv[3]) : 10;
      g_autoptr(FpPrint) p = NULL;
      if (!g_file_get_contents (argv[2], &buf, &len, &e) || !(p = fp_print_deserialize ((guchar *) buf, len, &e)))
        { g_printerr ("load: %s\n", e->message); return 1; }
      g_autoptr(GPtrArray) both = g_ptr_array_new ();
      g_autoptr(FpPrint) p2 = NULL;
      g_ptr_array_add (both, p);
      if (argc > 4)
        {
          g_autofree gchar *buf2 = NULL;
          if (!g_file_get_contents (argv[4], &buf2, &len, &e) || !(p2 = fp_print_deserialize ((guchar *) buf2, len, &e)))
            { g_printerr ("load: %s\n", e->message); return 1; }
          g_ptr_array_add (both, p2);
        }
      while (yes + no < times)
        {
          gboolean match = FALSE;
          g_print ("swipe %d: ", yes + no + 1);
          g_autoptr(FpPrint) hit = NULL;
          gboolean ok = p2 ? fp_device_identify_sync (d, both, NULL, NULL, NULL, &hit, NULL, &e)
                           : fp_device_verify_sync (d, p, NULL, NULL, NULL, &match, NULL, &e);
          match = match || hit;
          if (!ok)
            {
              g_print ("%s\n", e->message);
              if (e->domain != FP_DEVICE_RETRY) break;
              again++; g_clear_error (&e); continue;
            }
          match ? yes++ : no++;
          g_print ("%s\n", match ? "MATCH" : "no match");
        }
      g_print ("matched %d, not matched %d, asked again %d\n", yes, no, again);
    }
  fp_device_close_sync (d, NULL, NULL);
  return 0;
}
