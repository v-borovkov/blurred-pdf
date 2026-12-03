#include "pdf.h"
#include <math.h>

static void pdf_clear_page_cache(PdfState *state)
{
    if (!state)
        return;
    for (int i = 0; i < PDF_CACHE_SLOTS; i++)
    {
        if (state->cache[i].surface)
        {
            cairo_surface_destroy(state->cache[i].surface);
            state->cache[i].surface = NULL;
        }
        state->cache[i].page_idx = -1;
        state->cache[i].width_px = 0;
        state->cache[i].height_px = 0;
        state->cache[i].last_used = 0;
    }
    state->cache_clock = 0;
}

gboolean pdf_load_file(PdfState *state, const char *path, GError **error)
{
    if (!state || !path)
        return FALSE;

    char *uri = g_filename_to_uri(path, NULL, error);
    if (!uri)
        return FALSE;

    PopplerDocument *doc = poppler_document_new_from_file(uri, NULL, error);
    g_free(uri);
    if (!doc)
        return FALSE;

    pdf_clear_page_cache(state);
    if (state->doc)
        g_object_unref(state->doc);
    g_free(state->current_path);
    g_free(state->page_widths);
    g_free(state->page_heights);

    state->doc = doc;
    state->current_path = g_strdup(path);
    state->num_pages = poppler_document_get_n_pages(doc);
    state->current_page = 0;
    state->sig_placed = FALSE;

    if (state->num_pages > 0)
    {
        state->page_widths = g_new0(double, state->num_pages);
        state->page_heights = g_new0(double, state->num_pages);
        for (int i = 0; i < state->num_pages; i++)
        {
            double pw = 595.0, ph = 842.0;
            PopplerPage *page = poppler_document_get_page(doc, i);
            if (page)
            {
                poppler_page_get_size(page, &pw, &ph);
                g_object_unref(page);
            }
            state->page_widths[i] = MAX(1.0, pw);
            state->page_heights[i] = MAX(1.0, ph);
        }
    }
    else
    {
        state->page_widths = NULL;
        state->page_heights = NULL;
    }
    return TRUE;
}

static void get_cached_page_dims(const PdfState *state, int idx, double *pw, double *ph)
{
    if (state && state->page_widths && state->page_heights && idx >= 0 && idx < state->num_pages)
    {
        *pw = state->page_widths[idx];
        *ph = state->page_heights[idx];
    }
    else
    {
        *pw = 595.0;
        *ph = 842.0;
    }
}

void pdf_get_page_dims(PdfState *state, int page_idx, double *out_w, double *out_h)
{
    get_cached_page_dims(state, page_idx, out_w, out_h);
}

int pdf_compute_total_height(PdfState *state, int viewport_w)
{
    if (!state || !state->doc || state->num_pages <= 0)
        return 0;

    double target_w = MAX(320.0, (double)viewport_w - 64.0) * state->zoom;
    const double gap = 18.0;

    if (state->view_mode == 2)
        return 0;

    if (state->view_mode == 1)
    {
        double pw, ph;
        get_cached_page_dims(state, state->current_page, &pw, &ph);
        return (int)(ph * (target_w / pw) + 36.0);
    }

    double total_h = 18.0;
    for (int i = 0; i < state->num_pages; i++)
    {
        double pw, ph;
        get_cached_page_dims(state, i, &pw, &ph);
        total_h += ph * (target_w / pw) + gap;
    }
    return (int)total_h;
}

static cairo_surface_t *get_or_render_cached_page(PdfState *state, int page_idx, int w_px, int h_px)
{
    if (!state || !state->doc || w_px <= 0 || h_px <= 0)
        return NULL;

    state->cache_clock++;

    /* 1. Fast LRU hit check */
    int victim = 0;
    guint64 oldest = G_MAXUINT64;
    for (int i = 0; i < PDF_CACHE_SLOTS; i++)
    {
        PdfPageCacheSlot *slot = &state->cache[i];
        if (slot->surface && slot->page_idx == page_idx &&
            slot->width_px == w_px && slot->height_px == h_px)
        {
            slot->last_used = state->cache_clock;
            return slot->surface;
        }
        if (!slot->surface)
        {
            victim = i;
            oldest = 0;
        }
        else if (slot->last_used < oldest)
        {
            oldest = slot->last_used;
            victim = i;
        }
    }

    /* 2. Cache miss: rasterize once into an offscreen ARGB32/RGB24 image surface */
    PopplerPage *page = poppler_document_get_page(state->doc, page_idx);
    if (!page)
        return NULL;

    double pw, ph;
    get_cached_page_dims(state, page_idx, &pw, &ph);

    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w_px, h_px);
    cairo_t *pcr = cairo_create(surf);
    cairo_set_source_rgb(pcr, 1.0, 1.0, 1.0);
    cairo_paint(pcr);
    cairo_scale(pcr, (double)w_px / pw, (double)h_px / ph);
    poppler_page_render(page, pcr);
    cairo_destroy(pcr);
    cairo_surface_flush(surf);
    g_object_unref(page);

    PdfPageCacheSlot *dst = &state->cache[victim];
    if (dst->surface)
        cairo_surface_destroy(dst->surface);
    dst->surface = surf;
    dst->page_idx = page_idx;
    dst->width_px = w_px;
    dst->height_px = h_px;
    dst->last_used = state->cache_clock;
    return surf;
}

static void render_single_sheet(PdfState *state, cairo_t *cr, int page_idx,
                                double px, double py, double rw, double rh)
{
    const BlurredSharedTheme *bt = blurred_theme_get();
    int w_px = MAX(1, (int)round(rw));
    int h_px = MAX(1, (int)round(rh));

    cairo_surface_t *cached = get_or_render_cached_page(state, page_idx, w_px, h_px);
    if (!cached)
        return;

    cairo_save(cr);
    cairo_rectangle(cr, px + 3.0, py + 5.0, rw, rh);
    cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.32);
    cairo_fill(cr);

    cairo_set_source_surface(cr, cached, round(px), round(py));
    cairo_paint(cr);
    cairo_restore(cr);

    if (state->sig_placed && state->sig_surface && state->sig_page == page_idx)
    {
        int sw_px = cairo_image_surface_get_width(state->sig_surface);
        int sh_px = cairo_image_surface_get_height(state->sig_surface);
        if (sw_px > 0 && sh_px > 0)
        {
            double disp_w = rw * 0.28 * state->sig_scale;
            double disp_h = disp_w * ((double)sh_px / (double)sw_px);
            double sx = px + state->sig_norm_x * rw;
            double sy = py + state->sig_norm_y * rh;
            const double bx = sx - 4.0, by = sy - 4.0, bw = disp_w + 8.0, bh = disp_h + 8.0;

            cairo_save(cr);
            cairo_translate(cr, sx, sy);
            cairo_scale(cr, disp_w / (double)sw_px, disp_h / (double)sh_px);
            cairo_set_source_surface(cr, state->sig_surface, 0.0, 0.0);
            cairo_paint(cr);
            cairo_restore(cr);

            cairo_save(cr);
            const double dashes[2] = {5.0, 4.0};
            cairo_set_dash(cr, dashes, 2, 0.0);
            cairo_rectangle(cr, bx, by, bw, bh);
            cairo_set_source_rgba(cr, bt->accent_mid.red, bt->accent_mid.green, bt->accent_mid.blue, 0.88);
            cairo_set_line_width(cr, 1.5);
            cairo_stroke(cr);
            cairo_set_dash(cr, NULL, 0, 0.0);

            const double rx_x = bx + bw, rx_y = by, hr = 10.5;
            cairo_set_source_rgba(cr, 0.90, 0.24, 0.28, 0.96);
            cairo_arc(cr, rx_x, rx_y, hr, 0, 2.0 * G_PI);
            cairo_fill(cr);
            cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.96);
            cairo_set_line_width(cr, 1.8);
            cairo_move_to(cr, rx_x - 3.8, rx_y - 3.8);
            cairo_line_to(cr, rx_x + 3.8, rx_y + 3.8);
            cairo_move_to(cr, rx_x + 3.8, rx_y - 3.8);
            cairo_line_to(cr, rx_x - 3.8, rx_y + 3.8);
            cairo_stroke(cr);

            const double rz_x = bx + bw, rz_y = by + bh;
            cairo_set_source_rgba(cr, bt->accent_mid.red, bt->accent_mid.green, bt->accent_mid.blue, 0.98);
            cairo_arc(cr, rz_x, rz_y, hr, 0, 2.0 * G_PI);
            cairo_fill(cr);
            cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.96);
            cairo_set_line_width(cr, 1.8);
            cairo_move_to(cr, rz_x - 3.8, rz_y - 3.8);
            cairo_line_to(cr, rz_x + 3.8, rz_y + 3.8);
            cairo_move_to(cr, rz_x + 0.5, rz_y + 3.8);
            cairo_line_to(cr, rz_x + 3.8, rz_y + 3.8);
            cairo_line_to(cr, rz_x + 3.8, rz_y + 0.5);
            cairo_stroke(cr);
            cairo_restore(cr);
        }
    }
}

void pdf_render_current_page(PdfState *state, cairo_t *cr, int width, int height)
{
    if (!state || width <= 10 || height <= 10)
        return;

    cairo_save(cr);
    pdf_clip_canvas_to_squircle(state->page_canvas, cr);
    const BlurredSharedTheme *bt = blurred_theme_get();

    if (!state->doc || state->num_pages <= 0)
    {
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 18.0);
        if (bt->is_light)
            cairo_set_source_rgba(cr, 0.12, 0.15, 0.22, 0.72);
        else
            cairo_set_source_rgba(cr, 0.94, 0.96, 1.0, 0.72);
        const char *msg = "Click \"Open PDF\" to view or sign a document";
        cairo_text_extents_t ext;
        cairo_text_extents(cr, msg, &ext);
        cairo_move_to(cr, (width - ext.width) / 2.0, height / 2.0);
        cairo_show_text(cr, msg);
        cairo_restore(cr);
        return;
    }

    int vp_w = state->scroll_win ? gtk_widget_get_width(state->scroll_win) : width;
    if (vp_w <= 64)
        vp_w = width;

    double target_w = MAX(320.0, (double)vp_w - 64.0) * state->zoom;

    if (state->view_mode == 2)
    {
        double pw, ph;
        get_cached_page_dims(state, state->current_page, &pw, &ph);
        int vp_h = state->scroll_win ? gtk_widget_get_height(state->scroll_win) : height;
        if (vp_h <= 64) vp_h = height;
        double avail_w = MAX(200.0, (double)vp_w - 48.0);
        double avail_h = MAX(200.0, (double)vp_h - 24.0);
        double scale = MIN(avail_w / pw, avail_h / ph) * state->zoom;
        double rw = pw * scale;
        double rh = ph * scale;
        double px = MAX(12.0, ((double)width - rw) / 2.0);
        double py = MAX(10.0, ((double)height - rh) / 2.0);
        render_single_sheet(state, cr, state->current_page, px, py, rw, rh);
        cairo_restore(cr);
        return;
    }

    if (state->view_mode == 1)
    {
        double pw, ph;
        get_cached_page_dims(state, state->current_page, &pw, &ph);
        double scale = target_w / pw;
        double rw = pw * scale;
        double rh = ph * scale;
        double px = MAX(16.0, ((double)width - rw) / 2.0);
        double py = 18.0;
        render_single_sheet(state, cr, state->current_page, px, py, rw, rh);
        cairo_restore(cr);
        return;
    }

    double scroll_y = 0.0;
    double vp_h = (double)height;
    if (state->scroll_win)
    {
        GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(state->scroll_win));
        if (vadj)
            scroll_y = gtk_adjustment_get_value(vadj);
        const int sh = gtk_widget_get_height(state->scroll_win);
        if (sh > 20)
            vp_h = (double)sh;
    }

    const double gap = 18.0;
    double cur_y = 18.0;
    for (int i = 0; i < state->num_pages; i++)
    {
        double pw, ph;
        get_cached_page_dims(state, i, &pw, &ph);
        double scale = target_w / pw;
        double rw = pw * scale;
        double rh = ph * scale;
        double px = MAX(16.0, ((double)width - rw) / 2.0);

        if (cur_y + rh >= scroll_y - 120.0 && cur_y <= scroll_y + vp_h + 120.0)
            render_single_sheet(state, cr, i, px, cur_y, rw, rh);

        cur_y += rh + gap;
    }
    cairo_restore(cr);
}

gboolean pdf_export_signed(PdfState *state, const char *out_path, GError **error)
{
    if (!state || !state->doc || !out_path)
    {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "No PDF loaded");
        return FALSE;
    }

    cairo_surface_t *pdf_surf = cairo_pdf_surface_create(out_path, 595.0, 842.0);
    if (cairo_surface_status(pdf_surf) != CAIRO_STATUS_SUCCESS)
    {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Failed to create output PDF");
        cairo_surface_destroy(pdf_surf);
        return FALSE;
    }

    cairo_t *cr = cairo_create(pdf_surf);

    for (int i = 0; i < state->num_pages; i++)
    {
        PopplerPage *page = poppler_document_get_page(state->doc, i);
        if (!page)
            continue;

        double pw = 595.0, ph = 842.0;

poppler_page_get_size(page, &pw, &ph);
cairo_pdf_surface_set_size(pdf_surf, pw, ph);
cairo_save(cr);
cairo_rectangle(cr, 0, 0, pw, ph);
cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
cairo_fill(cr);
poppler_page_render_for_printing(page, cr);
cairo_restore(cr);
if (state->sig_placed && state->sig_surface && state->sig_page == i)
{
int sw_px = cairo_image_surface_get_width(state->sig_surface);
int sh_px = cairo_image_surface_get_height(state->sig_surface);
if (sw_px > 0 && sh_px > 0)
{
double disp_w = pw * 0.28 * state->sig_scale;
double disp_h = disp_w * ((double)sh_px / (double)sw_px);
double sx = state->sig_norm_x * pw;
double sy = state->sig_norm_y * ph;
cairo_save(cr);
cairo_translate(cr, sx, sy);
cairo_scale(cr, disp_w / (double)sw_px, disp_h / (double)sh_px);
cairo_set_source_surface(cr, state->sig_surface, 0.0, 0.0);
cairo_paint(cr);
cairo_restore(cr);
}
}
cairo_show_page(cr);
g_object_unref(page);
}
cairo_destroy(cr);
cairo_surface_finish(pdf_surf);
cairo_surface_destroy(pdf_surf);
return TRUE;
}
void pdf_doc_cleanup(PdfState *state)
{
if (!state)
return;
pdf_clear_page_cache(state);
if (state->doc)
{
g_object_unref(state->doc);
state->doc = NULL;
}
if (state->sig_surface)
{
cairo_surface_destroy(state->sig_surface);
state->sig_surface = NULL;
}
if (state->pad_surface)
{
cairo_surface_destroy(state->pad_surface);
state->pad_surface = NULL;
}
g_free(state->page_widths);
state->page_widths = NULL;
g_free(state->page_heights);
state->page_heights = NULL;
g_free(state->current_path);
state->current_path = NULL;
}
