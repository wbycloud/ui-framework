#ifndef UI_FRAMEWORK_AI_OPERATION_H
#define UI_FRAMEWORK_AI_OPERATION_H
#include "capability_edit.h"
#include "images.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Optional application-owned task declaration. Register after the resource,
 * observation and reversible P4 actions. Input is copied on the UI thread.
 * Registration grants no authority. The host registry owns it until teardown.
 * See docs/xuanshu-operation-tasks-contract.md for the version 1 JSON format.
 * The optional selection_field profile in docs/assistant-selected-text.md
 * covers a single selected text value. Changing the selection must change
 * the resource revision. The registration alone does not disclose text. */
UI_API ui_status_t ui_ai_operation_register(ui_host_t *,const char *declaration_json);
/* A synchronous, read-only application check of the supplied fixed target.
 * Return OK for ready, or PERMISSION_DENIED with optional plain UTF-8 guidance.
 * The buffer holds up to 512 bytes plus NUL. The callback may run more than
 * once on the UI thread. Keep user_data valid until application teardown. */
#define UI_AI_OPERATION_HINT_BYTES 512u
typedef ui_status_t (*ui_ai_operation_preflight_fn)(const ui_cap_target_t *target,
    char *hint_utf8,size_t capacity,void *user_data);
UI_API ui_status_t ui_ai_operation_register_with_preflight(ui_host_t *,const char *declaration_json,
    ui_ai_operation_preflight_fn,void *user_data);
/* Local check only. The target must carry the read scope and exact binding
 * from ui_capability_bind. The caller supplies at least 513 bytes for hint.
 * With a registered check, the framework verifies the revision on both sides
 * of the callback. Legacy declarations have no application check. */
UI_API ui_status_t ui_ai_operation_preflight(ui_host_t *,const char *operation_id,
    const ui_cap_target_t *target,char *hint_utf8,size_t capacity);
/* Active declarations as a copied JSON array, released with ui_capability_release. */
UI_API ui_status_t ui_ai_operation_list(ui_host_t *,char **json);

#define UI_AI_PREVIEW_SIDE 512u
#define UI_AI_PREVIEW_PNG_BYTES (48u * 1024u)
typedef struct ui_ai_operation_preview_request {
    uint32_t size, version;
    const ui_cap_target_t *target;
    const char *run_id, *capability_id, *parameters_json;
    uint64_t generation;
} ui_ai_operation_preview_request_t;
/* Rendering is synchronous on the UI thread. Return a temporary straight-alpha
 * RGBA8 frame, top-down and already fitted within 512 x 512 without cropping.
 * Keep its data valid until the next render or application teardown. The
 * framework copies it before returning to dispatch and never commits here.
 * A declaration can opt into revising adopted work by naming one separate
 * reversible action as adopted_revision_action. Its preview and transaction
 * must render a complete replacement from the same verified application base. */
typedef ui_status_t (*ui_ai_operation_preview_fn)(const ui_ai_operation_preview_request_t *request,
    ui_rgba_desc_t *image,void *user_data);
UI_API ui_status_t ui_ai_operation_register_with_preview(ui_host_t *,const char *declaration_json,
    ui_ai_operation_preflight_fn,ui_ai_operation_preview_fn,void *user_data);
UI_API ui_status_t ui_ai_operation_preview_supported(ui_host_t *,const char *operation_id,int *supported);

#ifdef __cplusplus
}
#endif
#endif
