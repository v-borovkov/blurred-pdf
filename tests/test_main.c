#include "../src/pdf.h"

static void test_pdf_cairo_create_sign_and_export(void)
{
    char *tmp_dir = g_dir_make_tmp("blurred_pdf_test_XXXXXX", NULL);
    char *src_pdf = g_build_filename(tmp_dir, "sample.pdf", NULL);
    char *out_pdf = g_build_filename(tmp_dir, "signed_sample.pdf", NULL);

    /* Generate a 2-page test PDF via Cairo */
    cairo_surface_t *s = cairo_pdf_surface_create(src_pdf, 595.0, 842.0);
    cairo_t *cr = cairo_create(s);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 24.0);
    cairo_move_to(cr, 72.0, 120.0);
    cairo_show_text(cr, "Blurred PDF Test Page 1");
    cairo_show_page(cr);
    cairo_move_to(cr, 72.0, 120.0);
    cairo_show_text(cr, "Blurred PDF Test Page 2");
    cairo_show_page(cr);
    cairo_destroy(cr);
    cairo_surface_finish(s);
    cairo_surface_destroy(s);

    PdfState state;
    memset(&state, 0, sizeof(state));
    state.zoom = 1.0;
    state.sig_scale = 1.0;

    GError *err = NULL;
    g_assert_true(pdf_load_file(&state, src_pdf, &err));
    g_assert_no_error(err);
    g_assert_cmpint(state.num_pages, ==, 2);
    g_assert_cmpint(pdf_compute_total_height(&state, 900), >, 1000);

    /* Create a signature surface and place it on page 1 */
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

    /* Render preview & export signed PDF */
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
    g_free(tmp_dir);
}

int main(int argc, char **argv)
{
    g_setenv("GSK_RENDERER", "cairo", FALSE);
    g_setenv("GTK_A11Y", "none", FALSE);
    g_test_init(&argc, &argv, NULL);
    gtk_init();

    g_test_add_func("/pdf/create_sign_and_export", test_pdf_cairo_create_sign_and_export);
    return g_test_run();
}
