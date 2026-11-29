#include "pdf.h"
#include <math.h>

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

    if (state->doc)
        g_object_unref(state->doc);
    g_free(state->current_path);

    state->doc = doc;
    state->current_path = g_strdup(path);
    state->num_pages = poppler_document_get_n_pages(doc);
    state->current_page = 0;
    state->sig_placed = FALSE;
    return TRUE;
}

int pdf_compute_total_height(PdfState *state, int viewport_w)
{
    if (!state || !state->doc || state->num_pages <= 0)
        return 0;

    double target_w = MAX(320.0, (double)viewport_w - 64.0) * state->zoom;
    const double gap = 18.0;

    if (state->single_page_mode)
    {
        PopplerPage *page = poppler_document_get_page(state->doc, state->current_page);
        double pw = 595.0, ph = 842.0;
        if (page)
        {
            poppler_page_get_size(page, &pw, &ph);
            g_object_unref(page);
        }
        double scale = target_w / pw;
        return (int)(ph * scale + 36.0);
    }

    double total_h = 18.0;
    for (int i = 0; i < state->num_pages; i++)
    {
        PopplerPage *page = poppler_document_get_page(state->doc, i);
        double pw = 595.0, ph = 842.0;
        if (page)
        {
            poppler_page_get_size(page, &pw, &ph);
            g_object_unref(page);
        }
        double scale = target_w / pw;
        total_h += ph * scale + gap;
    }
    return (int)total_h;
}

static void render_single_sheet(PdfState *state, cairo_t *cr, int page_idx,
                                double px, double py, double rw, double rh, double scale)
{
    const BlurredSharedTheme *bt = blurred_theme_get();
    PopplerPage *page = poppler_document_get_page(state->doc, page_idx);
    if (!page)
        return;

    cairo_save(cr);
    cairo_rectangle(cr, px + 3.0, py + 5.0, rw, rh);
    cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.32);
    cairo_fill(cr);

    cairo_rectangle(cr, px, py, rw, rh);
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_fill_preserve(cr);
    cairo_clip(cr);

    cairo_translate(cr, px, py);
    cairo_scale(cr, scale, scale);
    poppler_page_render(page, cr);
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

            cairo_save(cr);
            const double dashes[2] = {5.0, 4.0};
            cairo_set_dash(cr, dashes, 2, 0.0);
            cairo_rectangle(cr, sx - 4.0, sy - 4.0, disp_w + 8.0, disp_h + 8.0);
            cairo_set_source_rgba(cr, bt->accent_mid.red, bt->accent_mid.green, bt->accent_mid.blue, 0.85);
            cairo_set_line_width(cr, 1.5);
            cairo_stroke(cr);
            cairo_set_dash(cr, NULL, 0, 0.0);

            cairo_translate(cr, sx, sy);
            cairo_scale(cr, disp_w / (double)sw_px, disp_h / (double)sh_px);
            cairo_set_source_surface(cr, state->sig_surface, 0.0, 0.0);
            cairo_paint(cr);
            cairo_restore(cr);
        }
    }

    g_object_unref(page);
}

void pdf_render_current_page(PdfState *state, cairo_t *cr, int width, int height)
{
    if (!state || width <= 10 || height <= 10)
        return;

    const BlurredSharedTheme *bt = blurred_theme_get();
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_BEST);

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
        return;
    }

    int vp_w = state->scroll_win ? gtk_widget_get_width(state->scroll_win) : width;
    if (vp_w <= 64)
        vp_w = width;

    double target_w = MAX(320.0, (double)vp_w - 64.0) * state->zoom;

    if (state->single_page_mode)
    {
        PopplerPage *page = poppler_document_get_page(state->doc, state->current_page);
        double pw = 595.0, ph = 842.0;
        if (page)
        {
            poppler_page_get_size(page, &pw, &ph);
            g_object_unref(page);
        }
        double scale = target_w / pw;
        double rw = pw * scale;
        double rh = ph * scale;
        double px = MAX(16.0, ((double)width - rw) / 2.0);
        double py = MAX(14.0, ((double)height - rh) / 2.0);
        render_single_sheet(state, cr, state->current_page, px, py, rw, rh, scale);
        return;
    }

    /* Continuous vertical stack fitted to window width */
    double scroll_y = 0.0;
    double vp_h = (double)height;
    if (state->scroll_win)
    {
        GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(state->scroll_win));
        if (vadj)
            scroll_y = gtk_adjustment_get_value(vadj);
        int sh = gtk_widget_get_height(state->scroll_win);
        if (sh > 20)
            vp_h = (double)sh;
    }

    const double gap = 18.0;
    double cur_y = 18.0;
    for (int i = 0; i < state->num_pages; i++)
    {
        PopplerPage *page = poppler_document_get_page(state->doc, i);
        double pw = 595.0, ph = 842.0;
        if (page)
        {
            poppler_page_get_size(page, &pw, &ph);
            g_object_unref(page);
        }
        double scale = target_w / pw;
        double rw = pw * scale;
        double rh = ph * scale;
        double px = MAX(16.0, ((double)width - rw) / 2.0);

        /* Cull off-screen pages for smooth 60fps scrolling on large PDFs */
        if (cur_y + rh >= scroll_y - 200.0 && cur_y <= scroll_y + vp_h + 200.0)
            render_single_sheet(state, cr, i, px, cur_y, rw, rh, scale);

        cur_y += rh + gap;
    }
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
g_free(state->current_path);
state->current_path = NULL;
}
