#ifndef EXAMPLE_NATIVE_PANEL_H
#define EXAMPLE_NATIVE_PANEL_H
#include "ui_framework/ai_assistant.h"

/* Example source, not a new DLL interface. The UI thread borrows a dedicated
 * trusted Light view, its workspace and the owner's already configured Service.
 * Initialize to zero. Keep all three alive until detach returns OK. */
typedef struct example_chat_panel {
    ui_ai_service_t *service;
    ui_web_view_t *view;
    uint64_t send;
    char run[65];
    const char *notice;
    int busy,dirty;
} example_chat_panel_t;

ui_status_t example_chat_attach(example_chat_panel_t *,ui_workspace_t *,ui_ai_service_t *,ui_web_view_t *);
/* Optionally call after attach and on the owner's theme-change callback. */
ui_status_t example_chat_theme(example_chat_panel_t *,int dark);
ui_status_t example_chat_tick(example_chat_panel_t *);
ui_status_t example_chat_detach(example_chat_panel_t *);
#endif
