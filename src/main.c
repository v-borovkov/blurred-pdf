#include "pdf.h"
#ifndef UNIT_TEST
static void on_open_files(GApplication *app, GFile **files, gint n_files, const gchar *hint, gpointer user_data)
{
(void)hint;
(void)user_data;
g_application_activate(app);
if (n_files > 0 && files[0])
{
char *path = g_file_get_path(files[0]);
if (path)
{
pdf_open_path_from_cli(GTK_APPLICATION(app), path);
g_free(path);
}
}
}
int main(int argc, char **argv)
{
g_setenv("GSK_RENDERER", "gl", FALSE);
g_setenv("GTK_A11Y", "none", FALSE);
GtkApplication *app = gtk_application_new("com.github.blurredpdf", G_APPLICATION_HANDLES_OPEN);
g_signal_connect(app, "activate", G_CALLBACK(activate_pdf), NULL);
g_signal_connect(app, "open", G_CALLBACK(on_open_files), NULL);
int status = g_application_run(G_APPLICATION(app), argc, argv);
g_object_unref(app);
return status;
}
#endif
