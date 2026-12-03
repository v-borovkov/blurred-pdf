#include "pdf.h"
#include <math.h>

static void build_squircle_path(cairo_t *cr, double x, double y, double w, double h, double rx, double ry, double n)
{
    if (rx > w / 2.0) rx = w / 2.0;
    if (ry > h / 2.0) ry = h / 2.0;

    const int steps = 200;
    const double exp_val = 2.0 / n;

    double cx_tr = x + w - rx, cy_tr = y + ry;
    double cx_br = x + w - rx, cy_br = y + h - ry;
    double cx_bl = x + rx, cy_bl = y + h - ry;
    double cx_tl = x + rx, cy_tl = y + ry;

    cairo_new_sub_path(cr);

    for (int i = 0; i <= steps; i++)
    {
        double t = -G_PI_2 + (G_PI_2 * i) / steps;
        double cos_t = cos(t), sin_t = sin(t);
        double px = cx_tr + rx * copysign(pow(fabs(cos_t), exp_val), cos_t);
        double py = cy_tr + ry * copysign(pow(fabs(sin_t), exp_val), sin_t);
        if (i == 0) cairo_move_to(cr, px, py);
        else cairo_line_to(cr, px, py);
    }
    for (int i = 0; i <= steps; i++)
    {
        double t = (G_PI_2 * i) / steps;
        double cos_t = cos(t), sin_t = sin(t);
        cairo_line_to(cr, cx_br + rx * copysign(pow(fabs(cos_t), exp_val), cos_t),
                          cy_br + ry * copysign(pow(fabs(sin_t), exp_val), sin_t));
    }
    for (int i = 0; i <= steps; i++)
    {
        double t = G_PI_2 + (G_PI_2 * i) / steps;
        double cos_t = cos(t), sin_t = sin(t);
        cairo_line_to(cr, cx_bl + rx * copysign(pow(fabs(cos_t), exp_val), cos_t),
                          cy_bl + ry * copysign(pow(fabs(sin_t), exp_val), sin_t));
    }
    for (int i = 0; i <= steps; i++)
    {
        double t = G_PI + (G_PI_2 * i) / steps;
        double cos_t = cos(t), sin_t = sin(t);
        cairo_line_to(cr, cx_tl + rx * copysign(pow(fabs(cos_t), exp_val), cos_t),
                          cy_tl + ry * copysign(pow(fabs(sin_t), exp_val), sin_t));
    }
    cairo_close_path(cr);
}

static void cairo_concave_header_path(cairo_t *cr, double x, double y, double w, double h_center, double dip)
{
    double y_bottom = y + h_center;
    double y_tip = y + h_center + dip;
    double curve_w = 46.0;

    cairo_new_sub_path(cr);
    cairo_move_to(cr, x, y);
    cairo_line_to(cr, x + w, y);
    cairo_line_to(cr, x + w, y_tip);
    cairo_curve_to(cr, x + w, y_bottom, x + w - curve_w * 0.45, y_bottom, x + w - curve_w, y_bottom);
    cairo_line_to(cr, x + curve_w, y_bottom);
    cairo_curve_to(cr, x + curve_w * 0.45, y_bottom, x, y_bottom, x, y_tip);
    cairo_close_path(cr);
}

void pdf_clip_canvas_to_squircle(GtkWidget *canvas, cairo_t *cr)
{
    if (!canvas || !cr)
        return;
    GtkWidget *toplevel = gtk_widget_get_ancestor(canvas, GTK_TYPE_WINDOW);
    if (!toplevel || !GTK_IS_WINDOW(toplevel))
        return;
    if (gtk_window_is_maximized(GTK_WINDOW(toplevel)))
        return;

    int win_w = gtk_widget_get_width(toplevel);
    int win_h = gtk_widget_get_height(toplevel);
    if (win_w <= 40 || win_h <= 40)
        return;

    const BlurredSharedTheme *bt = blurred_theme_get();
    double pad = (bt->shadow_enabled && bt->shadow_intensity > 0.01) ? 14.0 : 2.0;
    double w = (double)win_w - pad * 2.0;
    double h = (double)win_h - pad * 2.0;
    if (w <= 0 || h <= 0)
        return;

    graphene_point_t pt_in = GRAPHENE_POINT_INIT(0.0f, 0.0f);
    graphene_point_t pt_win;
    if (!gtk_widget_compute_point(canvas, toplevel, &pt_in, &pt_win))
        return;

    double rx = w * bt->rx_ratio;
    double ry = bt->ry;
    double n = bt->exponent_n;

    build_squircle_path(cr,
                        (pad + 2.0) - (double)pt_win.x,
                        (pad + 2.0) - (double)pt_win.y,
                        w - 4.0,
                        h - 4.0,
                        rx, ry, n);
    cairo_clip(cr);
}

void on_draw_pdf_bg(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data)
{
    (void)data;
    if (width <= 0 || height <= 0)
        return;

    GtkWidget *toplevel = area ? gtk_widget_get_ancestor(GTK_WIDGET(area), GTK_TYPE_WINDOW) : NULL;
    gboolean is_max = (toplevel && GTK_IS_WINDOW(toplevel)) ? gtk_window_is_maximized(GTK_WINDOW(toplevel)) : FALSE;

    const BlurredSharedTheme *bt = blurred_theme_get();
    double pad = is_max ? 0.0 : ((bt->shadow_enabled && bt->shadow_intensity > 0.01) ? 14.0 : 2.0);
    double x = pad, y = pad;
    double w = (double)width - pad * 2.0;
    double h = (double)height - pad * 2.0;
    if (w <= 0 || h <= 0)
        return;

    double rx = is_max ? 0.0 : (w * bt->rx_ratio);
    double ry = is_max ? 0.0 : bt->ry;
    double n = bt->exponent_n;

    cairo_set_antialias(cr, CAIRO_ANTIALIAS_BEST);
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_paint(cr);
    cairo_restore(cr);

    if (!is_max && bt->shadow_enabled && bt->shadow_intensity > 0.01)
    {
        for (int i = 14; i >= 1; i--)
        {
            double spread = (double)i * 0.95;
            double y_off = (double)i * 0.35;
            double alpha = (0.008 + (14.0 - i) * 0.0022) * bt->shadow_intensity;
            cairo_save(cr);
            build_squircle_path(cr, x - spread, y - spread + y_off, w + spread * 2.0, h + spread * 2.0, rx + spread, ry + spread, n);
            cairo_set_source_rgba(cr, 10.0 / 255.0, 14.0 / 255.0, 22.0 / 255.0, alpha);
            cairo_fill(cr);
            cairo_restore(cr);
        }
    }

    cairo_save(cr);
    build_squircle_path(cr, x + 1.0, y + 1.0, w - 2.0, h - 2.0, rx, ry, n);
    cairo_clip(cr);

    cairo_pattern_t *card_grad = cairo_pattern_create_linear(x, y, x, y + h);
    if (bt->is_light)
    {
        cairo_pattern_add_color_stop_rgb(card_grad, 0.0, 248.0 / 255.0, 250.0 / 255.0, 253.0 / 255.0);
        cairo_pattern_add_color_stop_rgb(card_grad, 1.0, 238.0 / 255.0, 242.0 / 255.0, 248.0 / 255.0);
    }
    else
    {
        cairo_pattern_add_color_stop_rgb(card_grad, 0.0, 35.0 / 255.0, 40.0 / 255.0, 52.0 / 255.0);
        cairo_pattern_add_color_stop_rgb(card_grad, 1.0, 26.0 / 255.0, 30.0 / 255.0, 40.0 / 255.0);
    }
    cairo_set_source(cr, card_grad);
    cairo_paint(cr);
    cairo_pattern_destroy(card_grad);
    cairo_restore(cr);
}

void on_draw_pdf_chrome(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data)
{
    (void)data;
    if (width <= 0 || height <= 0)
        return;

    GtkWidget *toplevel = area ? gtk_widget_get_ancestor(GTK_WIDGET(area), GTK_TYPE_WINDOW) : NULL;
    gboolean is_max = (toplevel && GTK_IS_WINDOW(toplevel)) ? gtk_window_is_maximized(GTK_WINDOW(toplevel)) : FALSE;

    const BlurredSharedTheme *bt = blurred_theme_get();
    double pad = is_max ? 0.0 : ((bt->shadow_enabled && bt->shadow_intensity > 0.01) ? 14.0 : 2.0);
    double x = pad, y = pad;
    double w = (double)width - pad * 2.0;
    double h = (double)height - pad * 2.0;
    if (w <= 0 || h <= 0)
        return;

    double rx = is_max ? 0.0 : (w * bt->rx_ratio);
    double ry = is_max ? 0.0 : bt->ry;
    double n = bt->exponent_n;

    cairo_set_antialias(cr, CAIRO_ANTIALIAS_BEST);
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_paint(cr);
    cairo_restore(cr);

    /* Mask out anything outside the superellipse silhouette so scrolled PDF pages never poke past corners */
    if (!is_max)
    {
        cairo_save(cr);
        cairo_rectangle(cr, 0, 0, width, height);
        build_squircle_path(cr, x + 1.0, y + 1.0, w - 2.0, h - 2.0, rx, ry, n);
        cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
        cairo_clip(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
        cairo_paint(cr);
        cairo_restore(cr);
    }

    cairo_save(cr);
    build_squircle_path(cr, x + 1.0, y + 1.0, w - 2.0, h - 2.0, rx, ry, n);
    cairo_clip(cr);

    /* Concave-Bottom 3D Sculpted Header above scrolled content */
    double hdr_center_h = 74.0;
    double hdr_ear_dip = 24.0;

    for (int i = 16; i >= 1; i--)
    {
        cairo_save(cr);
        cairo_concave_header_path(cr, x, y + i * 1.25, w, hdr_center_h, hdr_ear_dip);
        double alpha = (bt->is_light ? 0.008 : 0.016) + (16.0 - i) * (bt->is_light ? 0.0018 : 0.0034);
        cairo_set_source_rgba(cr, 8.0 / 255.0, 10.0 / 255.0, 16.0 / 255.0, alpha);
        cairo_fill(cr);
        cairo_restore(cr);
    }

    cairo_pattern_t *dark_hdr_grad = cairo_pattern_create_linear(x, y, x, y + hdr_center_h + hdr_ear_dip);
    if (bt->is_light)
    {
        cairo_pattern_add_color_stop_rgb(dark_hdr_grad, 0.00, 1.0, 1.0, 1.0);
        cairo_pattern_add_color_stop_rgb(dark_hdr_grad, 0.45, 244.0 / 255.0, 247.0 / 255.0, 252.0 / 255.0);
        cairo_pattern_add_color_stop_rgb(dark_hdr_grad, 0.90, 232.0 / 255.0, 237.0 / 255.0, 245.0 / 255.0);
        cairo_pattern_add_color_stop_rgb(dark_hdr_grad, 1.00, 224.0 / 255.0, 230.0 / 255.0, 240.0 / 255.0);
    }
    else
    {
        cairo_pattern_add_color_stop_rgb(dark_hdr_grad, 0.00, 86.0 / 255.0, 94.0 / 255.0, 112.0 / 255.0);
        cairo_pattern_add_color_stop_rgb(dark_hdr_grad, 0.45, 70.0 / 255.0, 77.0 / 255.0, 93.0 / 255.0);
        cairo_pattern_add_color_stop_rgb(dark_hdr_grad, 0.90, 56.0 / 255.0, 62.0 / 255.0, 76.0 / 255.0);
        cairo_pattern_add_color_stop_rgb(dark_hdr_grad, 1.00, 48.0 / 255.0, 53.0 / 255.0, 66.0 / 255.0);
    }

    cairo_concave_header_path(cr, x, y, w, hdr_center_h, hdr_ear_dip);
    cairo_set_source(cr, dark_hdr_grad);
    cairo_fill_preserve(cr);
    cairo_pattern_destroy(dark_hdr_grad);

    cairo_set_source_rgba(cr, 165.0 / 255.0, 178.0 / 255.0, 204.0 / 255.0, 0.45);
    cairo_set_line_width(cr, 1.3);
    cairo_stroke(cr);

    /* Outer Accent Superellipse Rim */
    build_squircle_path(cr, x + 1.0, y + 1.0, w - 2.0, h - 2.0, rx, ry, n);
    cairo_pattern_t *rim = cairo_pattern_create_linear(x, y, x + w, y + h);
    cairo_pattern_add_color_stop_rgba(rim, 0.0, bt->accent_start.red, bt->accent_start.green, bt->accent_start.blue, 0.92);
    cairo_pattern_add_color_stop_rgba(rim, 0.5, bt->accent_mid.red, bt->accent_mid.green, bt->accent_mid.blue, 0.95);
    cairo_pattern_add_color_stop_rgba(rim, 1.0, bt->accent_end.red, bt->accent_end.green, bt->accent_end.blue, 0.90);
    cairo_set_source(cr, rim);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);
    cairo_pattern_destroy(rim);

    cairo_restore(cr);
}
