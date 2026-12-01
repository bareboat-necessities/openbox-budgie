/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   prompt.c for the Openbox Budgie window manager
   Copyright (c) 2008        Dana Jansens
   Copyright (c) 2026        Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   See the COPYING file for a copy of the GNU General Public License.
*/

#include "prompt.h"
#include "openbox.h"
#include "client.h"
#include "gettext.h"

#include <gtk/gtk.h>
#include <gdk/gdkx.h>

static GList *prompt_list = NULL;

void prompt_startup(gboolean reconfig)
{
    (void)reconfig;
}

void prompt_shutdown(gboolean reconfig)
{
    GList *it, *next;

    if (reconfig) return;

    for (it = prompt_list; it; it = next) {
        ObPrompt *p = it->data;
        next = g_list_next(it);
        if (p->cleanup) p->cleanup(p, p->data);
    }
    g_assert(prompt_list == NULL);
}

ObPrompt* prompt_new(const gchar *msg, const gchar *title,
                     const ObPromptAnswer *answers, gint n_answers,
                     gint default_result, gint cancel_result,
                     ObPromptCallback func, ObPromptCleanup cleanup,
                     gpointer data)
{
    ObPrompt *self;
    ObPromptAnswer defanswer = { _("OK"), 0 };
    gint i;

    if (!answers) {
        answers = &defanswer;
        n_answers = 1;
    }

    self = g_slice_new0(ObPrompt);
    self->ref = 1;
    self->func = func;
    self->cleanup = cleanup;
    self->data = data;
    self->default_result = default_result;
    self->cancel_result = cancel_result;
    self->msg = g_strdup(msg);
    self->title = g_strdup(title);
    self->n_answers = n_answers;
    self->answers = g_new(ObPromptAnswer, n_answers);
    for (i = 0; i < n_answers; ++i) {
        self->answers[i].text = g_strdup(answers[i].text);
        self->answers[i].result = answers[i].result;
    }

    prompt_list = g_list_prepend(prompt_list, self);
    return self;
}

void prompt_ref(ObPrompt *self)
{
    ++self->ref;
}

void prompt_unref(ObPrompt *self)
{
    gint i;

    if (self && --self->ref == 0) {
        prompt_hide(self);
        prompt_list = g_list_remove(prompt_list, self);
        for (i = 0; i < self->n_answers; ++i)
            g_free((gchar*)self->answers[i].text);
        g_free(self->answers);
        g_free(self->msg);
        g_free(self->title);
        g_slice_free(ObPrompt, self);
    }
}

static void run_callback(ObPrompt *self, gint result)
{
    gboolean clean = TRUE;

    prompt_ref(self);
    prompt_hide(self);
    if (self->func)
        clean = self->func(self, result, self->data);
    if (clean && self->cleanup)
        self->cleanup(self, self->data);
    prompt_unref(self);
}

static void on_response(GtkDialog *d, gint response, gpointer data)
{
    ObPrompt *self = data;
    gint result;

    (void)d;
    if (response >= 0 && response < self->n_answers)
        result = self->answers[response].result;
    else
        result = self->cancel_result;
    run_callback(self, result);
}

void prompt_show(ObPrompt *self, ObClient *parent, gboolean modal)
{
    GtkWidget *d;
    gint i;

    if (self->mapped) {
        gtk_window_present(GTK_WINDOW(self->dialog));
        return;
    }

    d = gtk_message_dialog_new(NULL, 0, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
                               "%s", self->msg);
    gtk_window_set_title(GTK_WINDOW(d), self->title ? self->title
                                                    : _("Openbox Budgie"));
    gtk_window_set_role(GTK_WINDOW(d), "openbox-budgie-prompt");
    gtk_window_set_keep_above(GTK_WINDOW(d), TRUE);
    for (i = 0; i < self->n_answers; ++i) {
        gtk_dialog_add_button(GTK_DIALOG(d), self->answers[i].text, i);
        if (self->answers[i].result == self->default_result)
            gtk_dialog_set_default_response(GTK_DIALOG(d), i);
    }
    g_signal_connect(d, "response", G_CALLBACK(on_response), self);

    gtk_widget_realize(d);
    if (parent) {
        /* make it transient for the client, so it is placed over it and
           stays with it (and is modal for it when asked) */
        GdkDisplay *display = gtk_widget_get_display(d);
        GdkWindow *pw = gdk_x11_window_foreign_new_for_display(display,
                                                               parent->window);
        if (pw) {
            gdk_window_set_transient_for(gtk_widget_get_window(d), pw);
            g_object_unref(pw);
        }
        if (modal)
            gdk_window_set_modal_hint(gtk_widget_get_window(d), TRUE);
    } else
        gtk_window_set_position(GTK_WINDOW(d), GTK_WIN_POS_CENTER_ALWAYS);

    self->dialog = d;
    self->mapped = TRUE;
    gtk_widget_show(d);
}

void prompt_hide(ObPrompt *self)
{
    if (!self->mapped) return;
    self->mapped = FALSE;
    gtk_widget_destroy(GTK_WIDGET(self->dialog));
    self->dialog = NULL;
}

void prompt_cancel(ObPrompt *self)
{
    run_callback(self, self->cancel_result);
}

static gboolean prompt_show_message_cb(ObPrompt *p, int res, gpointer data)
{
    (void)p; (void)res; (void)data;
    return TRUE; /* call the cleanup func */
}

static void prompt_show_message_cleanup(ObPrompt *p, gpointer data)
{
    (void)data;
    prompt_unref(p);
}

ObPrompt* prompt_show_message(const gchar *msg, const gchar *title,
                              const gchar *answer)
{
    ObPrompt *p;
    ObPromptAnswer ans[] = {
        { answer, 0 }
    };

    p = prompt_new(msg, title, ans, 1, 0, 0,
                   prompt_show_message_cb, prompt_show_message_cleanup, NULL);
    prompt_show(p, NULL, FALSE);
    return p;
}
