#ifndef UI_FRAMEWORK_AI_ASSISTANT_H
#define UI_FRAMEWORK_AI_ASSISTANT_H
#include "ai_model_view.h"
#include "ai_coordinator.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Independent v1 extension. Existing model, graph and Service layouts stay intact.
 * Enable before opening the same Service. Only a new database starts at the
 * existing schema 3. Existing databases retain their explicit migration gates. */
typedef struct ui_ai_assistant_policy {
    uint32_t size, version;
    uint32_t request_limit, deadline_ms;
    uint64_t budget_nano_usd, input_rate_nano_usd, output_rate_nano_usd;
    const char *price_version, *price_evidence_sha256;
    const char *meter_profile, *meter_evidence_sha256;
} ui_ai_assistant_policy_t;

typedef struct ui_ai_assistant_attachment {
    uint32_t size, version;
    const char *name_utf8, *media_type;
    const void *bytes;
    size_t byte_count;
} ui_ai_assistant_attachment_t;

typedef struct ui_ai_assistant_request {
    uint32_t size, version;
    ui_ai_real_task_t task;
    const ui_cap_target_v2_t *targets;
    size_t target_count;
    /* Array in target order. Each item has capabilities and profiles arrays,
     * with optional per-target fields and capability-keyed parameters fixed by
     * a completed form. Omitted fields retain the task's read projection.
     * Per-target fields restrict read-tool results as well as specialist evidence.
     * An optional application operation uses [{"operation":"registered-id"}],
     * one fixed write target, empty history/projection and no attachments or parent.
     * The trusted composer can additionally name adopted_run for the current
     * verified artwork from ui_ai_assistant_adopted_source. This starts a new
     * task and conveys no action approval. */
    const char *permissions_json;
    const ui_ai_assistant_attachment_t *attachments;
    size_t attachment_count;
    const char *parent_run_id;
} ui_ai_assistant_request_t;

typedef enum ui_ai_assistant_control {
    UI_AI_ASSISTANT_TAKEOVER = 1,
    UI_AI_ASSISTANT_RETURN = 2
} ui_ai_assistant_control_t;

typedef struct ui_ai_assistant_display_binding {
    uint32_t size, version;
    ui_ai_graph_light_binding_t binding;
    uint64_t generation;
    ui_ai_model_display_check_fn check;
    void *user_data;
} ui_ai_assistant_display_binding_t;

typedef struct ui_ai_assistant_undo_binding {
    uint32_t size, version;
    ui_web_view_t *view;
    const char *control_id, *run_id, *node_id, *binding_hash;
    uint64_t generation;
    ui_ai_model_display_check_fn check;
    void *user_data;
} ui_ai_assistant_undo_binding_t;

typedef struct ui_ai_assistant_send_binding {
    uint32_t size, version;
    ui_web_view_t *view;
    const char *control_id;
    /* Called on the UI thread only for a qualified operation of this control.
     * Submit at most one proposal from the displayed draft and visible scope. */
    ui_status_t (*submit)(void *user_data);
    void *user_data;
} ui_ai_assistant_send_binding_t;

UI_API ui_status_t ui_ai_assistant_enable(ui_ai_service_t *, const ui_ai_assistant_policy_t *);
UI_API ui_status_t ui_ai_assistant_catalog(ui_ai_service_t *, uint64_t instance_id, char **json);
/* Pure bounded identity check. Caller owns any durable local blob/preview.
 * Text bytes are copied into the admitted task snapshot. A native composer can
 * explicitly attach PNG bytes to a vision request, up to 48 KiB per image. */
UI_API ui_status_t ui_ai_assistant_attachment_hash(const ui_ai_assistant_attachment_t *, char sha256[65]);
/* Zero targets submit a text conversation on the same assistant. Use an empty
 * permissions array and empty capability and field projections. Only explicitly
 * selected history and attachments are included. PNG stays local for the legacy
 * confirmation path. The trusted composer can send selected PNGs with no tools. */
UI_API ui_status_t ui_ai_assistant_propose(ui_ai_service_t *, const ui_ai_assistant_request_t *, char run_id[65]);
/* In the callback, the first proposal consumes the gesture and may send after
 * its durable acceptance. Uses ui_ai_model_unbind for the returned binding. */
UI_API ui_status_t ui_ai_assistant_bind_light_send(ui_ai_service_t *,const ui_ai_assistant_send_binding_t *,uint64_t *);
/* Provider support for the configured model and local metering profile. Each
 * proposed request must still satisfy the normal metering and transport gates. */
UI_API ui_status_t ui_ai_assistant_vision_supported(ui_ai_service_t *,int *supported);
/* Read the live source identity for an operation opted into adopted revisions.
 * NOT_FOUND means no retained matching adoption. VALIDATION_FAILED means the
 * last adoption of this object has a different revision. No authority is issued. */
UI_API ui_status_t ui_ai_assistant_adopted_source(ui_ai_service_t *,const ui_cap_target_v2_t *,
    const char *operation_id,char run_id[65]);
typedef enum ui_ai_draft_check {
    UI_AI_DRAFT_UNCHECKED=0, UI_AI_DRAFT_CHECKING=1, UI_AI_DRAFT_CHECKED=2
} ui_ai_draft_check_t;
typedef struct ui_ai_assistant_draft {
    uint32_t size,version;
    uint64_t generation;
    size_t png_bytes;
    ui_ai_draft_check_t visual_check;
    char sha256[65];
} ui_ai_assistant_draft_t;
/* Read or copy the live preview. The caller owns its output buffer. A NULL
 * buffer queries length and identity. No data or authority revives on reopen. */
UI_API ui_status_t ui_ai_assistant_get_draft(ui_ai_service_t *,const char *run_id,
    ui_ai_assistant_draft_t *,void *png,size_t capacity);
/* The live composer's actual initial request, after disclosure was saved.
 * Read-only, owned by the caller via ui_ai_release. Unavailable after reopen. */
UI_API ui_status_t ui_ai_assistant_inspect_request(ui_ai_service_t *,const char *run_id,char **json);
/* A revision consumes a qualified composer gesture for this exact draft.
 * Network delivery and results are asynchronous on the root task. */
UI_API ui_status_t ui_ai_assistant_revise_draft(ui_ai_service_t *,const char *run_id,
    uint64_t generation,const char *instruction_utf8);
UI_API ui_status_t ui_ai_assistant_discard_draft(ui_ai_service_t *,const char *run_id,uint64_t generation);
/* Prepare an unconfirmed local repair of a live, failed first-round operation.
 * The service keeps the original response and fixed target. No model request
 * is sent. Adopting the repair and executing the action each need trusted
 * confirmation of their complete displayed scope. */
UI_API ui_status_t ui_ai_assistant_repair_propose(ui_ai_service_t *, const char *failed_run_id, char run_id[65]);
UI_API ui_status_t ui_ai_assistant_get(ui_ai_service_t *, const char *run_id, char **json);
UI_API ui_status_t ui_ai_assistant_get_disclosure(ui_ai_service_t *, const char *run_id, char **json);
UI_API ui_status_t ui_ai_assistant_control(ui_ai_service_t *, const char *run_id, ui_ai_assistant_control_t);
UI_API ui_status_t ui_ai_assistant_bind_light_display(ui_ai_service_t *, const ui_ai_assistant_display_binding_t *, uint64_t *);
/* New explicit local P4 undo, with its own trusted source and displayed receipt.
 * It neither resumes a root task nor grants model authority. */
UI_API ui_status_t ui_ai_assistant_bind_node_undo(ui_ai_service_t *, const ui_ai_assistant_undo_binding_t *, uint64_t *);

/* Stable, explicitly named local account identity, independent of a task DB.
 * NULL path selects the daily location. No legacy configuration is migrated.
 * The isolated runtime requires an explicit path. No secret is returned. */
UI_API ui_status_t ui_ai_model_open_profile(ui_ai_service_t *, const char *path_utf8, const char *account_id);

#ifdef __cplusplus
}
#endif
#endif
