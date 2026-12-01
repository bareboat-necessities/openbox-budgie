/* -*- indent-tabs-mode: nil; tab-width: 4; c-basic-offset: 4; -*-

   prompt.h for the Openbox Budgie window manager
   Copyright (c) 2008        Dana Jansens
   Copyright (c) 2026        Openbox Budgie contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   See the COPYING file for a copy of the GNU General Public License.
*/

/* Window-manager prompts (e.g. "kill this unresponsive window?", exit
   confirmation, configuration errors) shown as GTK message dialogs.  The
   dialogs are ordinary top-level windows on GTK's display connection, so
   they are managed like any other client; GTK provides keyboard handling
   and accessibility. */

#ifndef ob__prompt_h
#define ob__prompt_h

#include <glib.h>

struct _ObClient;

typedef struct _ObPrompt       ObPrompt;
typedef struct _ObPromptAnswer ObPromptAnswer;

typedef gboolean (*ObPromptCallback)(ObPrompt *p, gint result, gpointer data);
typedef void (*ObPromptCleanup)(ObPrompt *p, gpointer data);

struct _ObPrompt
{
    gint ref;

    gchar *msg;
    gchar *title;
    ObPromptAnswer *answers;
    gint n_answers;

    gpointer dialog;      /*!< GtkMessageDialog while shown */
    gboolean mapped;

    gint default_result;
    gint cancel_result;

    ObPromptCallback func;
    ObPromptCleanup cleanup;
    gpointer data;
};

struct _ObPromptAnswer {
    const gchar *text;
    gint result;
};

void prompt_startup(gboolean reconfig);
void prompt_shutdown(gboolean reconfig);

/*! Create a new prompt
  @param answers A number of ObPromptAnswers which define the buttons which
                 will appear in the dialog from left to right, and the result
                 returned when they are selected.
  @param n_answers The number of answers
  @param default_result The result for the answer button selected by default
  @param cancel_result The result that is given if the dialog is closed instead
         of having a button presssed
  @param func The callback function which is called when the dialog is closed
         or a button is pressed
  @param cleanup The cleanup function which is called if the prompt system
         is shutting down, and someone is still holding a reference to the
         prompt.  It is also called if the callback returns TRUE.
  @param data User defined data which will be passed to the callback
*/
ObPrompt* prompt_new(const gchar *msg, const gchar *title,
                     const ObPromptAnswer *answers, gint n_answers,
                     gint default_result, gint cancel_result,
                     ObPromptCallback func, ObPromptCleanup cleanup,
                     gpointer data);
void prompt_ref(ObPrompt *self);
void prompt_unref(ObPrompt *self);

/*! Show the prompt.  It will be centered within the given client rather than
  just centered on the screen */
void prompt_show(ObPrompt *self, struct _ObClient *parent, gboolean modal);
void prompt_hide(ObPrompt *self);

/*! Close the prompt as if the user cancelled it */
void prompt_cancel(ObPrompt *self);

ObPrompt* prompt_show_message(const gchar *msg, const gchar *title,
                              const gchar *answer);

#endif
