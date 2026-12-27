/* C interface to the engine; no exceptions leave it. */
#pragma once
#include <glib.h>
G_BEGIN_DECLS
#define SWIPE_PIXELS (144 * 64)
#define SWIPE_FINGER_SIGNAL 150.0
typedef struct _SwipePicture SwipePicture;
double        swipe_signal (const guint16 *image, const guint16 *background);
SwipePicture *swipe_build (const guint16 *background, const guint16 *images, const double *times, int n);   /* NULL: failed */
gboolean      swipe_usable (const SwipePicture *p);                                                         /* large enough to compare */
double        swipe_area (const SwipePicture *p);
gboolean      swipe_learnable (const SwipePicture *p, int images);                                          /* good enough to learn from */
void          swipe_free (SwipePicture *p);
GVariant     *swipe_store (GPtrArray *pictures);                                                            /* floating */
GPtrArray    *swipe_load (GVariant *data);                                                                  /* NULL: not ours or damaged */
double        swipe_limit (void);                                                                           /* score needed */
gboolean      swipe_matches (const SwipePicture *probe, GPtrArray *learned, double *score);
G_END_DECLS
