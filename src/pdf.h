#ifndef PDF_H
#define PDF_H

#include <gtk/gtk.h>
#include <poppler.h>
#include <cairo-pdf.h>
#include "blurred_theme.h"

#define PDF_CACHE_SLOTS 8

typedef struct {
    int page_idx;
    int width_px;
    int height_px;
    guint64 last_used;
    cairo_surface_t *surface;
} PdfPageCacheSlot;

typedef struct {
    GtkApplication *app;
    GtkWidget *window;
    GtkWidget *scroll_win;
    GtkWidget *page_canvas;
    GtkWidget *page_label;
    GtkWidget *zoom_label;
    GtkWidget *title_label;
    GtkWidget *mode_btn;
    GtkWidget *sign_btn;
    GtkWidget *export_btn;
    GtkWidget *sig_controls_box;

    PopplerDocument *doc;
    char *current_path;
    int num_pages;
    int current_page;
    double zoom;
    int view_mode; /* 0 = Continuous, 1 = 1:1 Page, 2 = Fit Page */
    guint64 last_page_wheel_us;

    /* Cached page dimensions & rendered page bitmap LRU cache */
    double *page_widths;
    double *page_heights;
    PdfPageCacheSlot cache[PDF_CACHE_SLOTS];
    guint64 cache_clock;

    /* Interactive Signature Overlay State */
    cairo_surface_t *sig_surface;
    gboolean sig_placed;
    int sig_page;
    double sig_norm_x;
    double sig_norm_y;
    double sig_scale;

    /* Drag state for moving signature on page */
    gboolean dragging_sig;
    gboolean resizing_sig;
    double drag_orig_sig_scale;
    double drag_start_x;
    double drag_start_y;
    double drag_orig_norm_x;
    double drag_orig_norm_y;

    /* Signature Pad Dialog state */
    cairo_surface_t *pad_surface;
    GdkRGBA pad_ink_color;
    gboolean pad_drawing;
    double pad_start_x;
    double pad_start_y;
    double pad_last_x;
    double pad_last_y;
} PdfState;

/* pdf_squircle.c */
void on_draw_pdf_bg(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data);
void pdf_clip_canvas_to_squircle(GtkWidget *canvas, cairo_t *cr);
void on_draw_pdf_chrome(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data);

/* pdf_doc.c */
gboolean pdf_load_file(PdfState *state, const char *path, GError **error);
void pdf_get_page_dims(PdfState *state, int page_idx, double *out_w, double *out_h);
int pdf_compute_total_height(PdfState *state, int viewport_w);
void pdf_render_current_page(PdfState *state, cairo_t *cr, int width, int height);
gboolean pdf_export_signed(PdfState *state, const char *out_path, GError **error);
void pdf_doc_cleanup(PdfState *state);

/* pdf_ui.c */
void activate_pdf(GtkApplication *app, gpointer user_data);
void pdf_open_path_from_cli(GtkApplication *app, const char *path);

#endif
