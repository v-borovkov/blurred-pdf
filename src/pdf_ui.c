#include "pdf.h"

static void sync_pdf_toolbar(PdfState *state)
{
    if (!state)
        return;

    if (state->title_label)
    {
        if (state->current_path)
        {
            char *base = g_path_get_basename(state->current_path);
            gtk_label_set_text(GTK_LABEL(state->title_label), base);
            g_free(base);
        }
        else
        {
            gtk_label_set_text(GTK_LABEL(state->title_label), "Blurred PDF");
        }
    }

    if (state->page_label)
    {
        char *ptxt = (state->num_pages > 0)
                         ? g_strdup_printf("Page %d / %d", state->current_page + 1, state->num_pages)
                         : g_strdup("No Document");
        gtk_label_set_text(GTK_LABEL(state->page_label), ptxt);
        g_free(ptxt);
    }

    if (state->zoom_label)
    {
        char *ztxt = g_strdup_printf("%.0f%%", state->zoom * 100.0);
        gtk_label_set_text(GTK_LABEL(state->zoom_label), ztxt);
        g_free(ztxt);
    }

    gboolean has_doc = (state->doc != NULL && state->num_pages > 0);
    if (state->sign_btn)
        gtk_widget_set_sensitive(state->sign_btn, has_doc);
    if (state->export_btn)
        gtk_widget_set_sensitive(state->export_btn, has_doc && state->sig_placed);
    if (state->sig_controls_box)
        gtk_widget_set_visible(state->sig_controls_box, has_doc && state->sig_placed);

    if (state->mode_btn)
    {
        gtk_button_set_label(GTK_BUTTON(state->mode_btn),
                             state->single_page_mode ? "1:1 Page" : "Continuous");
    }

    if (state->page_canvas)
    {
        if (has_doc)
        {
            int vp_w = state->scroll_win ? gtk_widget_get_width(state->scroll_win) : 900;
            if (vp_w <= 64) vp_w = 900;
            int req_w = (state->zoom > 1.01) ? (int)((vp_w - 32) * state->zoom) : 0;
            int req_h = pdf_compute_total_height(state, vp_w);
            gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(state->page_canvas), req_w);
            gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(state->page_canvas), req_h);
        }
        else
        {
            gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(state->page_canvas), 0);
            gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(state->page_canvas), 0);
        }
        gtk_widget_queue_draw(state->page_canvas);
    }
}

static gboolean on_canvas_scroll(GtkEventControllerScroll *ctrl, double dx, double dy, gpointer user_data)
{
    (void)dx;
    PdfState *state = (PdfState *)user_data;
    if (!state || !state->doc)
        return FALSE;

    GdkModifierType mods = gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(ctrl));
    if (mods & GDK_CONTROL_MASK)
    {
        if (dy < 0.0)
            state->zoom = MIN(3.5, state->zoom + 0.12);
        else if (dy > 0.0)
            state->zoom = MAX(0.4, state->zoom - 0.12);
        sync_pdf_toolbar(state);
        return TRUE;
    }
    return FALSE;
}

static void on_draw_pdf_page(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer user_data)
{
    (void)area;
    pdf_render_current_page((PdfState *)user_data, cr, width, height);
}

/* Dragging placed signature directly on the PDF canvas */
static void on_page_drag_begin(GtkGestureDrag *gesture, double start_x, double start_y, gpointer user_data)
{
    (void)gesture;
    PdfState *state = (PdfState *)user_data;
    if (!state || !state->doc || !state->sig_placed || state->sig_page != state->current_page)
        return;

    state->dragging_sig = TRUE;
    state->drag_start_x = start_x;
    state->drag_start_y = start_y;
    state->drag_orig_norm_x = state->sig_norm_x;
    state->drag_orig_norm_y = state->sig_norm_y;
}

static void on_page_drag_update(GtkGestureDrag *gesture, double offset_x, double offset_y, gpointer user_data)
{
    (void)gesture;
    PdfState *state = (PdfState *)user_data;
    if (!state || !state->dragging_sig || !state->page_canvas)
        return;

    int cw = gtk_widget_get_width(state->page_canvas);
    int ch = gtk_widget_get_height(state->page_canvas);
    if (cw <= 40 || ch <= 40)
        return;

    state->sig_norm_x = CLAMP(state->drag_orig_norm_x + offset_x / (double)(cw * 0.72), 0.02, 0.85);
    state->sig_norm_y = CLAMP(state->drag_orig_norm_y + offset_y / (double)(ch * 0.88), 0.02, 0.90);
    gtk_widget_queue_draw(state->page_canvas);
}

static void on_page_drag_end(GtkGestureDrag *gesture, double offset_x, double offset_y, gpointer user_data)
{
    (void)gesture;
    (void)offset_x;
    (void)offset_y;
    PdfState *state = (PdfState *)user_data;
    if (state)
        state->dragging_sig = FALSE;
}

/* Interactive Signature Pad Dialog */
static void on_draw_sig_pad(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer user_data)
{
    (void)area;
    PdfState *state = (PdfState *)user_data;
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_paint(cr);

    /* Subtle signature baseline */
    cairo_set_source_rgba(cr, 0.55, 0.62, 0.75, 0.45);
    cairo_set_line_width(cr, 1.2);
    cairo_move_to(cr, 24.0, height - 36.0);
    cairo_line_to(cr, width - 24.0, height - 36.0);
    cairo_stroke(cr);

    if (state && state->pad_surface)
    {
        cairo_set_source_surface(cr, state->pad_surface, 0.0, 0.0);
        cairo_paint(cr);
    }
}

static void on_pad_drag_begin(GtkGestureDrag *g, double sx, double sy, gpointer user_data)
{
    (void)g;
    PdfState *state = (PdfState *)user_data;
    state->pad_drawing = TRUE;
    state->pad_last_x = sx;
    state->pad_last_y = sy;
}

static void on_pad_drag_update(GtkGestureDrag *g, double ox, double oy, gpointer user_data)
{
    PdfState *state = (PdfState *)user_data;
    if (!state->pad_drawing || !state->pad_surface)
        return;

    double nx = state->pad_last_x + ox;
    double ny = state->pad_last_y + oy;

    cairo_t *cr = cairo_create(state->pad_surface);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_BEST);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_set_line_width(cr, 3.2);
    cairo_set_source_rgba(cr, state->pad_ink_color.red, state->pad_ink_color.green, state->pad_ink_color.blue, 1.0);
    cairo_move_to(cr, state->pad_last_x, state->pad_last_y);
    cairo_line_to(cr, nx, ny);
    cairo_stroke(cr);
    cairo_destroy(cr);

    state->pad_last_x = nx;
    state->pad_last_y = ny;

    GtkWidget *da = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(g));
    if (da)
        gtk_widget_queue_draw(da);
}

static void on_pad_drag_end(GtkGestureDrag *g, double ox, double oy, gpointer user_data)
{
    (void)g;
    (void)ox;
    (void)oy;
    PdfState *state = (PdfState *)user_data;
    state->pad_drawing = FALSE;
}

static void on_pad_clear_clicked(GtkButton *btn, gpointer user_data)
{
    PdfState *state = (PdfState *)user_data;
    if (state->pad_surface)
    {
        cairo_t *cr = cairo_create(state->pad_surface);
        cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
        cairo_paint(cr);
        cairo_destroy(cr);
    }
    GtkWidget *da = g_object_get_data(G_OBJECT(btn), "pad-canvas");
    if (da)
        gtk_widget_queue_draw(da);
}

static void on_pad_ink_black(GtkButton *b, gpointer u) { (void)b; gdk_rgba_parse(&((PdfState *)u)->pad_ink_color, "#111827"); }
static void on_pad_ink_blue(GtkButton *b, gpointer u)  { (void)b; gdk_rgba_parse(&((PdfState *)u)->pad_ink_color, "#1D4ED8"); }
static void on_pad_ink_red(GtkButton *b, gpointer u)   { (void)b; gdk_rgba_parse(&((PdfState *)u)->pad_ink_color, "#B91C1C"); }

static void on_pad_apply_clicked(GtkButton *btn, gpointer user_data)
{
    PdfState *state = (PdfState *)user_data;
    if (state->pad_surface)
    {
        if (state->sig_surface)
            cairo_surface_destroy(state->sig_surface);

        int w = cairo_image_surface_get_width(state->pad_surface);
        int h = cairo_image_surface_get_height(state->pad_surface);
        state->sig_surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
        cairo_t *cr = cairo_create(state->sig_surface);
        cairo_set_source_surface(cr, state->pad_surface, 0.0, 0.0);
        cairo_paint(cr);
        cairo_destroy(cr);

        state->sig_placed = TRUE;
        state->sig_page = state->current_page;
        state->sig_norm_x = 0.56;
        state->sig_norm_y = 0.78;
        state->sig_scale = 1.0;
        sync_pdf_toolbar(state);
    }

    GtkWindow *dlg = g_object_get_data(G_OBJECT(btn), "pad-dialog");
    if (dlg)
        gtk_window_destroy(dlg);
}

static void on_open_sign_pad_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    PdfState *state = (PdfState *)user_data;
    if (!state || !state->doc)
        return;

    if (state->pad_surface)
        cairo_surface_destroy(state->pad_surface);
    state->pad_surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 460, 180);
    gdk_rgba_parse(&state->pad_ink_color, "#1D4ED8");

    GtkWidget *dlg = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(dlg), "Draw Signature");
    gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(state->window));
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 500, 290);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_start(vbox, 16);
    gtk_widget_set_margin_end(vbox, 16);
    gtk_widget_set_margin_top(vbox, 14);
    gtk_widget_set_margin_bottom(vbox, 14);

    GtkWidget *hint = gtk_label_new("Draw your signature below, then click \"Place on PDF\" (drag it anywhere on the page)");
    gtk_widget_set_halign(hint, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(vbox), hint);

    GtkWidget *da = gtk_drawing_area_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(da), 460);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(da), 180);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(da), on_draw_sig_pad, state, NULL);

    GtkGesture *drag = gtk_gesture_drag_new();
    g_signal_connect(drag, "drag-begin", G_CALLBACK(on_pad_drag_begin), state);
    g_signal_connect(drag, "drag-update", G_CALLBACK(on_pad_drag_update), state);
    g_signal_connect(drag, "drag-end", G_CALLBACK(on_pad_drag_end), state);
    gtk_widget_add_controller(da, GTK_EVENT_CONTROLLER(drag));
    gtk_box_append(GTK_BOX(vbox), da);

    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *b_blk = gtk_button_new_with_label("Black Ink");
    GtkWidget *b_blu = gtk_button_new_with_label("Blue Ink");
    GtkWidget *b_red = gtk_button_new_with_label("Red Ink");
    GtkWidget *b_clr = gtk_button_new_with_label("Clear");
    GtkWidget *b_ok  = gtk_button_new_with_label("Place on PDF");
    gtk_widget_add_css_class(b_ok, "suggested-action");

    GtkWidget *sp = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(sp, TRUE);

    g_signal_connect(b_blk, "clicked", G_CALLBACK(on_pad_ink_black), state);
    g_signal_connect(b_blu, "clicked", G_CALLBACK(on_pad_ink_blue), state);
    g_signal_connect(b_red, "clicked", G_CALLBACK(on_pad_ink_red), state);
    g_object_set_data(G_OBJECT(b_clr), "pad-canvas", da);
    g_signal_connect(b_clr, "clicked", G_CALLBACK(on_pad_clear_clicked), state);
    g_object_set_data(G_OBJECT(b_ok), "pad-dialog", dlg);
    g_signal_connect(b_ok, "clicked", G_CALLBACK(on_pad_apply_clicked), state);

    gtk_box_append(GTK_BOX(bar), b_blk);
    gtk_box_append(GTK_BOX(bar), b_blu);

gtk_box_append(GTK_BOX(bar), b_red);
gtk_box_append(GTK_BOX(bar), b_clr);
gtk_box_append(GTK_BOX(bar), sp);
gtk_box_append(GTK_BOX(bar), b_ok);
gtk_box_append(GTK_BOX(vbox), bar);
gtk_window_set_child(GTK_WINDOW(dlg), vbox);
gtk_window_present(GTK_WINDOW(dlg));
}

static void on_open_dialog_finish(GObject *src, GAsyncResult *res, gpointer user_data)
{
    PdfState *state = (PdfState *)user_data;
    g_autoptr(GFile) file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(src), res, NULL);
    if (!file)
        return;

    char *path = g_file_get_path(file);
    if (path)
    {
        pdf_load_file(state, path, NULL);
        sync_pdf_toolbar(state);
        g_free(path);
    }
}

static void on_open_pdf_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    PdfState *state = (PdfState *)user_data;
    GtkFileDialog *dlg = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dlg, "Open PDF Document");

    GtkFileFilter *flt = gtk_file_filter_new();
    gtk_file_filter_set_name(flt, "PDF Documents (*.pdf)");
    gtk_file_filter_add_mime_type(flt, "application/pdf");
    GListStore *filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
    g_list_store_append(filters, flt);
    gtk_file_dialog_set_filters(dlg, G_LIST_MODEL(filters));

    gtk_file_dialog_open(dlg, GTK_WINDOW(state->window), NULL, on_open_dialog_finish, state);
    g_object_unref(flt);
    g_object_unref(filters);
    g_object_unref(dlg);
}

static void on_export_dialog_finish(GObject *src, GAsyncResult *res, gpointer user_data)
{
    PdfState *state = (PdfState *)user_data;
    g_autoptr(GFile) file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(src), res, NULL);
    if (!file)
        return;

    char *out_path = g_file_get_path(file);
    if (out_path)
    {
        if (pdf_export_signed(state, out_path, NULL))
        {
            pdf_load_file(state, out_path, NULL);
            sync_pdf_toolbar(state);
        }
        g_free(out_path);
    }
}

static void on_export_pdf_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    PdfState *state = (PdfState *)user_data;
    if (!state || !state->doc || !state->sig_placed)
        return;

    GtkFileDialog *dlg = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dlg, "Export Signed PDF");
    if (state->current_path)
    {
        char *dir_path = g_path_get_dirname(state->current_path);
        char *base = g_path_get_basename(state->current_path);
        char *suggested = g_strdup_printf("signed_%s", base);
        g_autoptr(GFile) init_dir = g_file_new_for_path(dir_path);
        gtk_file_dialog_set_initial_folder(dlg, init_dir);
        gtk_file_dialog_set_initial_name(dlg, suggested);
        g_free(dir_path);
        g_free(base);
        g_free(suggested);
    }
    gtk_file_dialog_save(dlg, GTK_WINDOW(state->window), NULL, on_export_dialog_finish, state);
    g_object_unref(dlg);
}

static void on_toggle_view_mode_clicked(GtkButton *b, gpointer u)
{
    (void)b;
    PdfState *s = (PdfState *)u;
    s->single_page_mode = !s->single_page_mode;
    sync_pdf_toolbar(s);
}

static void on_vscroll_value_changed(GtkAdjustment *adj, gpointer u)
{
    PdfState *s = (PdfState *)u;
    if (!s || !s->doc || s->num_pages <= 0 || s->single_page_mode)
        return;
    double val = gtk_adjustment_get_value(adj);
    double upper = MAX(1.0, gtk_adjustment_get_upper(adj));
    int est_page = CLAMP((int)((val / upper) * (double)s->num_pages), 0, s->num_pages - 1);
    if (est_page != s->current_page)
    {
        s->current_page = est_page;
        if (s->page_label)
        {
            char *ptxt = g_strdup_printf("Page %d / %d", s->current_page + 1, s->num_pages);
            gtk_label_set_text(GTK_LABEL(s->page_label), ptxt);
            g_free(ptxt);
        }
    }
    if (s->page_canvas)
        gtk_widget_queue_draw(s->page_canvas);
}

static void on_prev_page_clicked(GtkButton *b, gpointer u)
{
    (void)b;
    PdfState *s = (PdfState *)u;
    if (s->doc && s->current_page > 0)
    {
        s->current_page--;
        sync_pdf_toolbar(s);
    }
}

static void on_next_page_clicked(GtkButton *b, gpointer u)
{
    (void)b;
    PdfState *s = (PdfState *)u;
    if (s->doc && s->current_page + 1 < s->num_pages)
    {
        s->current_page++;
        sync_pdf_toolbar(s);
    }
}

static void on_zoom_out_clicked(GtkButton *b, gpointer u)
{
    (void)b;
    PdfState *s = (PdfState *)u;
    s->zoom = MAX(0.4, s->zoom - 0.15);
    sync_pdf_toolbar(s);
}

static void on_zoom_in_clicked(GtkButton *b, gpointer u)
{
    (void)b;
    PdfState *s = (PdfState *)u;
    s->zoom = MIN(3.0, s->zoom + 0.15);
    sync_pdf_toolbar(s);
}

static void on_sig_smaller_clicked(GtkButton *b, gpointer u)
{
    (void)b;
    PdfState *s = (PdfState *)u;
    s->sig_scale = MAX(0.35, s->sig_scale - 0.15);
    if (s->page_canvas) gtk_widget_queue_draw(s->page_canvas);
}

static void on_sig_larger_clicked(GtkButton *b, gpointer u)
{
    (void)b;
    PdfState *s = (PdfState *)u;
    s->sig_scale = MIN(2.4, s->sig_scale + 0.15);
    if (s->page_canvas) gtk_widget_queue_draw(s->page_canvas);
}

static void on_sig_remove_clicked(GtkButton *b, gpointer u)
{
    (void)b;
    PdfState *s = (PdfState *)u;
    s->sig_placed = FALSE;
    sync_pdf_toolbar(s);
}

static void on_min_clicked(GtkButton *b, GtkWindow *w) { (void)b; gtk_window_minimize(w); }
static void on_max_clicked(GtkButton *b, GtkWindow *w)
{
    (void)b;
    if (gtk_window_is_maximized(w)) gtk_window_unmaximize(w);
    else gtk_window_maximize(w);
}
static void on_close_clicked(GtkButton *b, GtkWindow *w) { (void)b; gtk_window_close(w); }

static void on_pdf_destroy(GtkWidget *w, gpointer user_data)
{
    (void)w;
    pdf_doc_cleanup((PdfState *)user_data);
}

static void load_pdf_css(void)
{
    GtkCssProvider *provider = gtk_css_provider_new();
    if (g_file_test("src/pdf.css", G_FILE_TEST_EXISTS))
        gtk_css_provider_load_from_path(provider, "src/pdf.css");
    else if (g_file_test(DATADIR "/pdf.css", G_FILE_TEST_EXISTS))
        gtk_css_provider_load_from_path(provider, DATADIR "/pdf.css");

    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(),
        GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
}

/* --- 8-Way Borderless Window Edge Resize --- */
static gboolean detect_resize_edge(GtkWidget *window, double x, double y, GdkSurfaceEdge *out_edge)
{
    int w = gtk_widget_get_width(window);
    int h = gtk_widget_get_height(window);
    const double margin = 10.0;

    if (gtk_window_is_maximized(GTK_WINDOW(window)))
        return FALSE;

    gboolean left = (x >= 0 && x <= margin);
    gboolean right = (x >= w - margin && x <= w);
    gboolean top = (y >= 0 && y <= margin);
    gboolean bottom = (y >= h - margin && y <= h);

    if (top && left)     { *out_edge = GDK_SURFACE_EDGE_NORTH_WEST; return TRUE; }
    if (top && right)    { *out_edge = GDK_SURFACE_EDGE_NORTH_EAST; return TRUE; }
    if (bottom && left)  { *out_edge = GDK_SURFACE_EDGE_SOUTH_WEST; return TRUE; }
    if (bottom && right) { *out_edge = GDK_SURFACE_EDGE_SOUTH_EAST; return TRUE; }
    if (left)            { *out_edge = GDK_SURFACE_EDGE_WEST;       return TRUE; }
    if (right)           { *out_edge = GDK_SURFACE_EDGE_EAST;       return TRUE; }
    if (top)             { *out_edge = GDK_SURFACE_EDGE_NORTH;      return TRUE; }
    if (bottom)          { *out_edge = GDK_SURFACE_EDGE_SOUTH;      return TRUE; }
    return FALSE;
}

static const char *cursor_name_for_edge(GdkSurfaceEdge edge)
{
    switch (edge)
    {
    case GDK_SURFACE_EDGE_NORTH_WEST: return "nw-resize";
    case GDK_SURFACE_EDGE_SOUTH_EAST: return "se-resize";
    case GDK_SURFACE_EDGE_NORTH_EAST: return "ne-resize";
    case GDK_SURFACE_EDGE_SOUTH_WEST: return "sw-resize";
    case GDK_SURFACE_EDGE_WEST:       return "w-resize";
    case GDK_SURFACE_EDGE_EAST:       return "e-resize";
    case GDK_SURFACE_EDGE_NORTH:      return "n-resize";
    case GDK_SURFACE_EDGE_SOUTH:      return "s-resize";
    default:                          return "default";
    }
}

static const char *active_resize_cursor_name = NULL;

static void apply_resize_cursor_at(GtkWidget *overlay, double x, double y)
{
    GtkWidget *window = gtk_widget_get_ancestor(overlay, GTK_TYPE_WINDOW);
    if (!window)
        return;

    GtkNative *native = gtk_widget_get_native(window);
    GdkSurface *surface = native ? gtk_native_get_surface(native) : NULL;

    graphene_point_t pt_in = GRAPHENE_POINT_INIT((float)x, (float)y);
    graphene_point_t pt_win;
    if (!gtk_widget_compute_point(overlay, window, &pt_in, &pt_win))
        pt_win = pt_in;

    GdkSurfaceEdge edge;
    if (detect_resize_edge(window, pt_win.x, pt_win.y, &edge))
    {
        const char *cname = cursor_name_for_edge(edge);
        gtk_widget_set_cursor_from_name(window, cname);
        gtk_widget_set_cursor_from_name(overlay, cname);
        if (surface && g_strcmp0(active_resize_cursor_name, cname) != 0)
        {
            GdkCursor *cursor = gdk_cursor_new_from_name(cname, NULL);
            if (cursor)
            {
                gdk_surface_set_cursor(surface, cursor);
                g_object_unref(cursor);
            }
            active_resize_cursor_name = cname;
        }
    }
    else if (active_resize_cursor_name != NULL)
    {
        gtk_widget_set_cursor_from_name(window, NULL);
        gtk_widget_set_cursor_from_name(overlay, NULL);
        if (surface)
            gdk_surface_set_cursor(surface, NULL);
        active_resize_cursor_name = NULL;
    }
}

static void on_pdf_pointer_motion(GtkEventControllerMotion *c, double x, double y, gpointer u)
{
    (void)c;
    apply_resize_cursor_at(GTK_WIDGET(u), x, y);
}

static void on_pdf_pointer_leave(GtkEventControllerMotion *c, gpointer u)
{
    (void)c;
    GtkWidget *overlay = GTK_WIDGET(u);
    GtkWidget *window = gtk_widget_get_ancestor(overlay, GTK_TYPE_WINDOW);
    if (window)
    {
        gtk_widget_set_cursor_from_name(window, NULL);
        GtkNative *native = gtk_widget_get_native(window);
        GdkSurface *surface = native ? gtk_native_get_surface(native) : NULL;
        if (surface)
            gdk_surface_set_cursor(surface, NULL);
    }
    gtk_widget_set_cursor_from_name(overlay, NULL);
    active_resize_cursor_name = NULL;
}

static void on_pdf_border_pressed(GtkGestureClick *gesture, int n_press, double x, double y, gpointer user_data)
{
    (void)n_press;
    GtkWidget *window = GTK_WIDGET(user_data);
    GdkSurfaceEdge edge;
    if (detect_resize_edge(window, x, y, &edge))
    {
        GtkNative *native = gtk_widget_get_native(window);
        GdkSurface *surface = gtk_native_get_surface(native);
        GdkEvent *event = gtk_gesture_get_last_event(GTK_GESTURE(gesture), NULL);
        if (GDK_IS_TOPLEVEL(surface) && event != NULL)
        {
            GdkDevice *device = gdk_event_get_device(event);
            guint32 timestamp = gdk_event_get_time(event);
            gdk_toplevel_begin_resize(GDK_TOPLEVEL(surface), edge, device, GDK_BUTTON_PRIMARY, x, y, timestamp);
            gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
        }
    }
}

void activate_pdf(GtkApplication *app, gpointer user_data)
{
    (void)user_data;
    load_pdf_css();

    PdfState *state = g_new0(PdfState, 1);
    state->app = app;
    state->zoom = 1.0;
    state->sig_scale = 1.0;
    g_object_set_data_full(G_OBJECT(app), "pdf-state", state, g_free);

    GtkWidget *win = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(win), "Blurred PDF");
    gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
    gtk_window_set_default_size(GTK_WINDOW(win), 980, 740);
    gtk_widget_set_size_request(win, 820, 600);
    gtk_widget_add_css_class(win, "blurred-pdf-window");
    state->window = win;
    g_signal_connect(win, "destroy", G_CALLBACK(on_pdf_destroy), state);

    active_resize_cursor_name = NULL;
    GtkWidget *overlay = gtk_overlay_new();
    GtkEventController *motion_ctrl = gtk_event_controller_motion_new();
    gtk_event_controller_set_propagation_phase(motion_ctrl, GTK_PHASE_CAPTURE);
    g_signal_connect(motion_ctrl, "motion", G_CALLBACK(on_pdf_pointer_motion), overlay);
    g_signal_connect(motion_ctrl, "leave", G_CALLBACK(on_pdf_pointer_leave), overlay);
    gtk_widget_add_controller(overlay, motion_ctrl);

    GtkGesture *resize_click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(resize_click), GDK_BUTTON_PRIMARY);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(resize_click), GTK_PHASE_CAPTURE);
    g_signal_connect(resize_click, "pressed", G_CALLBACK(on_pdf_border_pressed), win);
    gtk_widget_add_controller(overlay, GTK_EVENT_CONTROLLER(resize_click));

    GtkWidget *bg = gtk_drawing_area_new();
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(bg), on_draw_pdf_bg, NULL, NULL);
    blurred_theme_register_canvas(bg);
    gtk_overlay_set_child(GTK_OVERLAY(overlay), bg);

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(root, "pdf-root-box");

    /* Concave Frosted Header Bar */
    GtkWidget *wh = gtk_window_handle_new();
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_top(header, 27);
    gtk_widget_set_margin_start(header, 28);
    gtk_widget_set_margin_end(header, 28);

    GtkWidget *open_btn = gtk_button_new_with_label("Open PDF");
    gtk_widget_add_css_class(open_btn, "pdf-pill-btn");
    gtk_widget_set_valign(open_btn, GTK_ALIGN_CENTER);
    g_signal_connect(open_btn, "clicked", G_CALLBACK(on_open_pdf_clicked), state);

    GtkWidget *prev_btn = gtk_button_new_with_label("◀");
    GtkWidget *next_btn = gtk_button_new_with_label("▶");
    GtkWidget *page_lbl = gtk_label_new("No Document");
    gtk_widget_add_css_class(prev_btn, "pdf-pill-btn");
    gtk_widget_add_css_class(next_btn, "pdf-pill-btn");
    gtk_widget_add_css_class(page_lbl, "pdf-meta-lbl");
    gtk_widget_set_valign(prev_btn, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(next_btn, GTK_ALIGN_CENTER);
    g_signal_connect(prev_btn, "clicked", G_CALLBACK(on_prev_page_clicked), state);
    g_signal_connect(next_btn, "clicked", G_CALLBACK(on_next_page_clicked), state);
    state->page_label = page_lbl;

    GtkWidget *title_lbl = gtk_label_new("Blurred PDF");
    gtk_widget_set_hexpand(title_lbl, TRUE);
    gtk_widget_set_halign(title_lbl, GTK_ALIGN_CENTER);
    gtk_label_set_ellipsize(GTK_LABEL(title_lbl), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_add_css_class(title_lbl, "pdf-title");
    state->title_label = title_lbl;

    GtkWidget *zm_out = gtk_button_new_with_label("−");
    GtkWidget *zm_lbl = gtk_label_new("100%");
    GtkWidget *zm_in  = gtk_button_new_with_label("+");
    gtk_widget_add_css_class(zm_out, "pdf-pill-btn");
    gtk_widget_add_css_class(zm_in, "pdf-pill-btn");
    gtk_widget_add_css_class(zm_lbl, "pdf-meta-lbl");
    gtk_widget_set_valign(zm_out, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(zm_in, GTK_ALIGN_CENTER);
    g_signal_connect(zm_out, "clicked", G_CALLBACK(on_zoom_out_clicked), state);
    g_signal_connect(zm_in, "clicked", G_CALLBACK(on_zoom_in_clicked), state);
    state->zoom_label = zm_lbl;

    GtkWidget *mode_btn = gtk_button_new_with_label("Continuous");
gtk_widget_add_css_class(mode_btn, "pdf-pill-btn");
gtk_widget_set_valign(mode_btn, GTK_ALIGN_CENTER);
g_signal_connect(mode_btn, "clicked", G_CALLBACK(on_toggle_view_mode_clicked), state);
state->mode_btn = mode_btn;

GtkWidget *sign_btn = gtk_button_new_with_label("Sign PDF");
    gtk_widget_add_css_class(sign_btn, "pdf-pill-btn");
    gtk_widget_set_valign(sign_btn, GTK_ALIGN_CENTER);
    g_signal_connect(sign_btn, "clicked", G_CALLBACK(on_open_sign_pad_clicked), state);
    state->sign_btn = sign_btn;

    GtkWidget *exp_btn = gtk_button_new_with_label("Export Signed");
    gtk_widget_add_css_class(exp_btn, "pdf-primary-btn");
    gtk_widget_set_valign(exp_btn, GTK_ALIGN_CENTER);
    g_signal_connect(exp_btn, "clicked", G_CALLBACK(on_export_pdf_clicked), state);
    state->export_btn = exp_btn;

    GtkWidget *win_ctrl = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_valign(win_ctrl, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(win_ctrl, "pdf-win-ctrl");
    GtkWidget *min_b = gtk_button_new_from_icon_name("window-minimize-symbolic");
    GtkWidget *max_b = gtk_button_new_from_icon_name("window-maximize-symbolic");
    GtkWidget *cls_b = gtk_button_new_from_icon_name("window-close-symbolic");
    gtk_widget_add_css_class(min_b, "pdf-win-btn");
    gtk_widget_add_css_class(max_b, "pdf-win-btn");
    gtk_widget_add_css_class(cls_b, "pdf-win-btn");
    gtk_widget_set_valign(min_b, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(max_b, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(cls_b, GTK_ALIGN_CENTER);
    gtk_widget_set_size_request(min_b, 30, 30);
    gtk_widget_set_size_request(max_b, 30, 30);
    gtk_widget_set_size_request(cls_b, 30, 30);
    g_signal_connect(min_b, "clicked", G_CALLBACK(on_min_clicked), win);
    g_signal_connect(max_b, "clicked", G_CALLBACK(on_max_clicked), win);
    g_signal_connect(cls_b, "clicked", G_CALLBACK(on_close_clicked), win);

gtk_box_append(GTK_BOX(win_ctrl), min_b);
gtk_box_append(GTK_BOX(win_ctrl), max_b);
gtk_box_append(GTK_BOX(win_ctrl), cls_b);
gtk_box_append(GTK_BOX(header), open_btn);
gtk_box_append(GTK_BOX(header), prev_btn);
gtk_box_append(GTK_BOX(header), page_lbl);
gtk_box_append(GTK_BOX(header), next_btn);
gtk_box_append(GTK_BOX(header), title_lbl);
gtk_box_append(GTK_BOX(header), zm_out);
gtk_box_append(GTK_BOX(header), zm_lbl);
gtk_box_append(GTK_BOX(header), zm_in);
gtk_box_append(GTK_BOX(header), mode_btn);
gtk_box_append(GTK_BOX(header), sign_btn);
gtk_box_append(GTK_BOX(header), exp_btn);
gtk_box_append(GTK_BOX(header), win_ctrl);
gtk_window_handle_set_child(GTK_WINDOW_HANDLE(wh), header);
gtk_box_append(GTK_BOX(root), wh);
/* Signature Placement Toolbar (shown when signature is placed) */
GtkWidget *sig_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
gtk_widget_set_halign(sig_bar, GTK_ALIGN_CENTER);
GtkWidget *sig_hint = gtk_label_new("Signature placed — drag it anywhere on the page:");
gtk_widget_add_css_class(sig_hint, "pdf-meta-lbl");
GtkWidget *s_sm = gtk_button_new_with_label("Smaller");
GtkWidget *s_lg = gtk_button_new_with_label("Larger");
GtkWidget *s_rm = gtk_button_new_with_label("Remove");
gtk_widget_add_css_class(s_sm, "pdf-pill-btn");
gtk_widget_add_css_class(s_lg, "pdf-pill-btn");
gtk_widget_add_css_class(s_rm, "pdf-pill-btn");
g_signal_connect(s_sm, "clicked", G_CALLBACK(on_sig_smaller_clicked), state);
g_signal_connect(s_lg, "clicked", G_CALLBACK(on_sig_larger_clicked), state);
g_signal_connect(s_rm, "clicked", G_CALLBACK(on_sig_remove_clicked), state);
gtk_box_append(GTK_BOX(sig_bar), sig_hint);
gtk_box_append(GTK_BOX(sig_bar), s_sm);
gtk_box_append(GTK_BOX(sig_bar), s_lg);
gtk_box_append(GTK_BOX(sig_bar), s_rm);
state->sig_controls_box = sig_bar;
gtk_box_append(GTK_BOX(root), sig_bar);
/* Scrollable PDF Page Canvas */
GtkWidget *scroll = gtk_scrolled_window_new();
state->scroll_win = scroll;
gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll));
if (vadj) g_signal_connect(vadj, "value-changed", G_CALLBACK(on_vscroll_value_changed), state);
gtk_widget_set_vexpand(scroll, TRUE);
gtk_widget_set_hexpand(scroll, TRUE);
GtkWidget *canvas = gtk_drawing_area_new();
gtk_widget_set_hexpand(canvas, TRUE);
gtk_widget_set_vexpand(canvas, TRUE);
gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(canvas), on_draw_pdf_page, state, NULL);
blurred_theme_register_canvas(canvas);
state->page_canvas = canvas;
GtkGesture *pdrag = gtk_gesture_drag_new();
g_signal_connect(pdrag, "drag-begin", G_CALLBACK(on_page_drag_begin), state);
g_signal_connect(pdrag, "drag-update", G_CALLBACK(on_page_drag_update), state);
g_signal_connect(pdrag, "drag-end", G_CALLBACK(on_page_drag_end), state);
gtk_widget_add_controller(canvas, GTK_EVENT_CONTROLLER(pdrag));

GtkEventController *sctrl = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
gtk_event_controller_set_propagation_phase(sctrl, GTK_PHASE_CAPTURE);
g_signal_connect(sctrl, "scroll", G_CALLBACK(on_canvas_scroll), state);
gtk_widget_add_controller(scroll, sctrl);

gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), canvas);
gtk_widget_set_margin_top(scroll, 86);
gtk_widget_set_margin_start(scroll, 18);
gtk_widget_set_margin_end(scroll, 18);
gtk_widget_set_margin_bottom(scroll, 22);

GtkWidget *chrome = gtk_drawing_area_new();
gtk_widget_set_can_target(chrome, FALSE);
gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(chrome), on_draw_pdf_chrome, NULL, NULL);
blurred_theme_register_canvas(chrome);

gtk_widget_set_valign(root, GTK_ALIGN_START);
gtk_overlay_add_overlay(GTK_OVERLAY(overlay), scroll);
gtk_overlay_add_overlay(GTK_OVERLAY(overlay), chrome);
gtk_overlay_add_overlay(GTK_OVERLAY(overlay), root);
gtk_window_set_child(GTK_WINDOW(win), overlay);
sync_pdf_toolbar(state);
gtk_window_present(GTK_WINDOW(win));
}
void pdf_open_path_from_cli(GtkApplication *app, const char *path)
{
PdfState *state = g_object_get_data(G_OBJECT(app), "pdf-state");
if (state && path)
{
pdf_load_file(state, path, NULL);
sync_pdf_toolbar(state);
}
}
