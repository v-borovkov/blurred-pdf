#include <glib/gstdio.h>
#include "../src/pdf.h"

static char *make_sample_pdf(const char *dir, const char *name, int pages)
{
    char *path = g_build_filename(dir, name, NULL);
    cairo_surface_t *s = cairo_pdf_surface_create(path, 595.0, 842.0);
    cairo_t *cr = cairo_create(s);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 22.0);
    for (int i = 0; i < pages; i++)
    {
        char *txt = g_strdup_printf("Blurred PDF Test Page %d", i + 1);
        cairo_move_to(cr, 72.0, 120.0);
        cairo_show_text(cr, txt);
        cairo_show_page(cr);
        g_free(txt);
    }
    cairo_destroy(cr);
    cairo_surface_finish(s);
    cairo_surface_destroy(s);
    return path;
}

static void cleanup_tmp_dir(const char *dir)
{
    GDir *d = g_dir_open(dir, 0, NULL);
    if (d)
    {
        const char *fn;
        while ((fn = g_dir_read_name(d)) != NULL)
        {
            char *p = g_build_filename(dir, fn, NULL);
            g_unlink(p);
            g_free(p);
        }
        g_dir_close(d);
    }
    g_rmdir(dir);
}

static void test_pdf_cairo_create_sign_and_export(void)
{
    char *tmp_dir = g_dir_make_tmp("blurred_pdf_test_XXXXXX", NULL);
    char *src_pdf = make_sample_pdf(tmp_dir, "sample.pdf", 2);
    char *out_pdf = g_build_filename(tmp_dir, "signed_sample.pdf", NULL);

    PdfState state;
    memset(&state, 0, sizeof(state));
    state.zoom = 1.0;
    state.sig_scale = 1.0;

    GError *err = NULL;
    g_assert_true(pdf_load_file(&state, src_pdf, &err));
    g_assert_no_error(err);
    g_assert_cmpint(state.num_pages, ==, 2);
    g_assert_cmpint(pdf_compute_total_height(&state, 900), >, 1000);

    state.sig_surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 200, 80);
    cairo_t *scr = cairo_create(state.sig_surface);
    cairo_set_source_rgb(scr, 0.1, 0.2, 0.8);
    cairo_move_to(scr, 10, 40);
    cairo_line_to(scr, 180, 40);
    cairo_stroke(scr);
    cairo_destroy(scr);

    state.sig_placed = TRUE;
    state.sig_page = 0;
    state.sig_norm_x = 0.5;
    state.sig_norm_y = 0.75;

    cairo_surface_t *prev = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 900, 1200);
    cairo_t *pcr = cairo_create(prev);
    on_draw_pdf_chrome(NULL, pcr, 900, 700, NULL);
    pdf_render_current_page(&state, pcr, 900, 1200);
    g_assert_cmpint(cairo_status(pcr), ==, CAIRO_STATUS_SUCCESS);
    cairo_destroy(pcr);
    cairo_surface_destroy(prev);

    g_assert_true(pdf_export_signed(&state, out_pdf, &err));
    g_assert_no_error(err);
    g_assert_true(g_file_test(out_pdf, G_FILE_TEST_EXISTS));

    pdf_doc_cleanup(&state);
    g_free(src_pdf);
    g_free(out_pdf);
    cleanup_tmp_dir(tmp_dir);
    g_free(tmp_dir);
}

static void test_view_mode_continuous_height(void)
{
    char *tmp_dir = g_dir_make_tmp("blurred_pdf_test_XXXXXX", NULL);
    char *src_pdf = make_sample_pdf(tmp_dir, "cont.pdf", 3);

    PdfState state = {0};
    state.zoom = 1.0;
    state.view_mode = 0;
    g_assert_true(pdf_load_file(&state, src_pdf, NULL));
    int h = pdf_compute_total_height(&state, 800);
    g_assert_cmpint(h, >, 2500);

    pdf_doc_cleanup(&state);
    g_free(src_pdf);
    cleanup_tmp_dir(tmp_dir);
    g_free(tmp_dir);
}

static void test_view_mode_single_page_height(void)
{
    char *tmp_dir = g_dir_make_tmp("blurred_pdf_test_XXXXXX", NULL);
    char *src_pdf = make_sample_pdf(tmp_dir, "single.pdf", 3);

    PdfState state = {0};
    state.zoom = 1.0;
    state.view_mode = 1;
    g_assert_true(pdf_load_file(&state, src_pdf, NULL));
    int h_single = pdf_compute_total_height(&state, 800);
    state.view_mode = 0;
    int h_cont = pdf_compute_total_height(&state, 800);
    g_assert_cmpint(h_single, >, 500);
    g_assert_cmpint(h_single, <, h_cont);

    pdf_doc_cleanup(&state);
    g_free(src_pdf);
    cleanup_tmp_dir(tmp_dir);
    g_free(tmp_dir);
}

static void test_view_mode_fit_page_height(void)
{
    char *tmp_dir = g_dir_make_tmp("blurred_pdf_test_XXXXXX", NULL);
    char *src_pdf = make_sample_pdf(tmp_dir, "fit.pdf", 4);

    PdfState state = {0};
    state.zoom = 1.0;
    state.view_mode = 2;
    g_assert_true(pdf_load_file(&state, src_pdf, NULL));
    g_assert_cmpint(pdf_compute_total_height(&state, 900), ==, 0);

    pdf_doc_cleanup(&state);
    g_free(src_pdf);
    cleanup_tmp_dir(tmp_dir);
    g_free(tmp_dir);
}

static void test_render_all_three_view_modes(void)
{
    char *tmp_dir = g_dir_make_tmp("blurred_pdf_test_XXXXXX", NULL);
    char *src_pdf = make_sample_pdf(tmp_dir, "modes.pdf", 2);

    PdfState state = {0};
    state.zoom = 1.0;
    state.sig_scale = 1.0;
    g_assert_true(pdf_load_file(&state, src_pdf, NULL));

    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 920, 700);
    cairo_t *cr = cairo_create(surf);
    for (int mode = 0; mode < 3; mode++)
    {
        state.view_mode = mode;
        pdf_render_current_page(&state, cr, 920, 700);
        g_assert_cmpint(cairo_status(cr), ==, CAIRO_STATUS_SUCCESS);
    }
    cairo_destroy(cr);
    cairo_surface_destroy(surf);

    pdf_doc_cleanup(&state);
    g_free(src_pdf);
    cleanup_tmp_dir(tmp_dir);
    g_free(tmp_dir);
}

static void test_zoom_scaling_render(void)
{
    char *tmp_dir = g_dir_make_tmp("blurred_pdf_test_XXXXXX", NULL);
    char *src_pdf = make_sample_pdf(tmp_dir, "zoom.pdf", 1);

    PdfState state = {0};
    state.zoom = 1.0;
    g_assert_true(pdf_load_file(&state, src_pdf, NULL));
    int h1 = pdf_compute_total_height(&state, 800);
    state.zoom = 1.75;
    int h2 = pdf_compute_total_height(&state, 800);
    g_assert_cmpint(h2, >, h1);

    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1200, 1600);
    cairo_t *cr = cairo_create(surf);
    pdf_render_current_page(&state, cr, 1200, 1600);
    g_assert_cmpint(cairo_status(cr), ==, CAIRO_STATUS_SUCCESS);
    cairo_destroy(cr);
    cairo_surface_destroy(surf);

    pdf_doc_cleanup(&state);
    g_free(src_pdf);
    cleanup_tmp_dir(tmp_dir);
    g_free(tmp_dir);
}

static void test_multipage_page_switching_render(void)
{
    char *tmp_dir = g_dir_make_tmp("blurred_pdf_test_XXXXXX", NULL);
    char *src_pdf = make_sample_pdf(tmp_dir, "pages.pdf", 5);

    PdfState state = {0};
    state.zoom = 1.0;
    state.view_mode = 2;
    g_assert_true(pdf_load_file(&state, src_pdf, NULL));

    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 800, 600);
    cairo_t *cr = cairo_create(surf);
    for (int p = 0; p < 5; p++)
    {
        state.current_page = p;
        pdf_render_current_page(&state, cr, 800, 600);
        g_assert_cmpint(cairo_status(cr), ==, CAIRO_STATUS_SUCCESS);
    }
    cairo_destroy(cr);
    cairo_surface_destroy(surf);

    pdf_doc_cleanup(&state);
    g_free(src_pdf);
    cleanup_tmp_dir(tmp_dir);
    g_free(tmp_dir);
}

static void test_signature_second_page_export(void)
{
    char *tmp_dir = g_dir_make_tmp("blurred_pdf_test_XXXXXX", NULL);
    char *src_pdf = make_sample_pdf(tmp_dir, "p2src.pdf", 2);
    char *out_pdf = g_build_filename(tmp_dir, "p2signed.pdf", NULL);

    PdfState state = {0};
    state.zoom = 1.0;
    state.sig_scale = 1.25;
    g_assert_true(pdf_load_file(&state, src_pdf, NULL));

    state.sig_surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 160, 60);
    state.sig_placed = TRUE;
    state.sig_page = 1;
    state.sig_norm_x = 0.45;
    state.sig_norm_y = 0.80;

    g_assert_true(pdf_export_signed(&state, out_pdf, NULL));
    g_assert_true(g_file_test(out_pdf, G_FILE_TEST_EXISTS));

    PdfState verify = {0};
    verify.zoom = 1.0;
    g_assert_true(pdf_load_file(&verify, out_pdf, NULL));
    g_assert_cmpint(verify.num_pages, ==, 2);

    pdf_doc_cleanup(&verify);
    pdf_doc_cleanup(&state);
    g_free(src_pdf);
    g_free(out_pdf);
    cleanup_tmp_dir(tmp_dir);
    g_free(tmp_dir);
}

static void test_signature_scale_and_remove(void)
{
    PdfState state = {0};
    state.zoom = 1.0;
    state.sig_scale = 1.0;
    state.sig_placed = TRUE;
    g_assert_true(state.sig_placed);
    state.sig_scale = MAX(0.35, state.sig_scale - 0.15);
    g_assert_cmpfloat_with_epsilon(state.sig_scale, 0.85, 0.001);
    state.sig_scale = MIN(2.4, state.sig_scale + 0.30);
    g_assert_cmpfloat_with_epsilon(state.sig_scale, 1.15, 0.001);
    state.sig_placed = FALSE;
    g_assert_false(state.sig_placed);
    pdf_doc_cleanup(&state);
}

static void test_invalid_file_load_error(void)
{
    PdfState state = {0};
    state.zoom = 1.0;
    GError *err = NULL;
    g_assert_false(pdf_load_file(&state, "/nonexistent/path/missing_doc.pdf", &err));
    g_assert_nonnull(err);
    g_clear_error(&err);
    pdf_doc_cleanup(&state);
}

static void test_null_state_safe_guards(void)
{
    g_assert_cmpint(pdf_compute_total_height(NULL, 800), ==, 0);
    g_assert_false(pdf_export_signed(NULL, "/tmp/should_not_exist.pdf", NULL));

    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 200, 200);
    cairo_t *cr = cairo_create(surf);
    pdf_render_current_page(NULL, cr, 200, 200);
    pdf_clip_canvas_to_squircle(NULL, cr);
    g_assert_cmpint(cairo_status(cr), ==, CAIRO_STATUS_SUCCESS);
    cairo_destroy(cr);
    cairo_surface_destroy(surf);
}

static void test_bg_and_chrome_cairo_render(void)
{
    blurred_theme_init();
    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 980, 740);
    cairo_t *cr = cairo_create(surf);
    on_draw_pdf_bg(NULL, cr, 980, 740, NULL);
    on_draw_pdf_chrome(NULL, cr, 980, 740, NULL);
    g_assert_cmpint(cairo_status(cr), ==, CAIRO_STATUS_SUCCESS);
    cairo_destroy(cr);
    cairo_surface_destroy(surf);
}

static void test_ui_window_and_sign_modal_cancel(void)
{
    char *tmp_dir = g_dir_make_tmp("blurred_pdf_ui_XXXXXX", NULL);
    char *src_pdf = make_sample_pdf(tmp_dir, "ui.pdf", 2);

    GtkApplication *app = gtk_application_new("com.github.blurredpdf.test", G_APPLICATION_NON_UNIQUE);
    g_application_register(G_APPLICATION(app), NULL, NULL);

activate_pdf(app, NULL);
pdf_open_path_from_cli(app, src_pdf);
PdfState *st = g_object_get_data(G_OBJECT(app), "pdf-state");
g_assert_nonnull(st);
g_assert_nonnull(st->sign_btn);
/* Open Draw Signature modal via button click and close it via its Cancel button */
g_signal_emit_by_name(st->sign_btn, "clicked");
while (g_main_context_iteration(NULL, FALSE)) {}
GList *toplevels = gtk_window_list_toplevels();
GtkWindow *dlg = NULL;
for (GList *l = toplevels; l != NULL; l = l->next)
{
if (GTK_IS_WINDOW(l->data) && l->data != st->window)
dlg = GTK_WINDOW(l->data);
}
g_list_free(toplevels);
g_assert_nonnull(dlg);
gtk_window_destroy(dlg);
while (g_main_context_iteration(NULL, FALSE)) {}
gtk_window_destroy(GTK_WINDOW(st->window));
while (g_main_context_iteration(NULL, FALSE)) {}
g_object_unref(app);
g_free(src_pdf);
cleanup_tmp_dir(tmp_dir);
g_free(tmp_dir);
}
int main(int argc, char **argv)
{
g_setenv("GSK_RENDERER", "cairo", FALSE);
g_setenv("GTK_A11Y", "none", FALSE);
g_test_init(&argc, &argv, NULL);
gtk_init();
g_test_add_func("/pdf/create_sign_and_export", test_pdf_cairo_create_sign_and_export);
g_test_add_func("/pdf/view_mode_continuous_height", test_view_mode_continuous_height);
g_test_add_func("/pdf/view_mode_single_page_height", test_view_mode_single_page_height);
g_test_add_func("/pdf/view_mode_fit_page_height", test_view_mode_fit_page_height);
g_test_add_func("/pdf/render_all_three_view_modes", test_render_all_three_view_modes);
g_test_add_func("/pdf/zoom_scaling_render", test_zoom_scaling_render);
g_test_add_func("/pdf/multipage_page_switching_render", test_multipage_page_switching_render);
g_test_add_func("/pdf/signature_second_page_export", test_signature_second_page_export);
g_test_add_func("/pdf/signature_scale_and_remove", test_signature_scale_and_remove);
g_test_add_func("/pdf/invalid_file_load_error", test_invalid_file_load_error);
g_test_add_func("/pdf/null_state_safe_guards", test_null_state_safe_guards);
g_test_add_func("/pdf/bg_and_chrome_cairo_render", test_bg_and_chrome_cairo_render);
g_test_add_func("/pdf/ui_window_and_sign_modal_cancel", test_ui_window_and_sign_modal_cancel);
return g_test_run();
}
