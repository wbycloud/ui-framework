#ifndef UI_LIGHT_DX_H
#define UI_LIGHT_DX_H

/* Private Light presenter. Called only from the owning HWND thread.
 * Pixels are top-down BGRX, tightly packed, borrowed until return. */
#include <windows.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct lw_dx lw_dx_t;
HRESULT lw_dx_create(HWND window, lw_dx_t **out);
HRESULT lw_dx_fade(lw_dx_t *dx, RECT fade, const void *start_pixels, unsigned remaining_ms);
void lw_dx_destroy(lw_dx_t *dx);

#ifdef __cplusplus
}
#endif
#endif
