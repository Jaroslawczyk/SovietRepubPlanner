#pragma once
// Force-included (build.bat /FI): ImGui asserts are logged by diag instead of aborting the game.
#ifdef __cplusplus
extern "C"
#endif
void DiagImAssert(const char* expr, const char* file, int line);
#define IM_ASSERT(_EXPR) ((_EXPR) ? (void)0 : DiagImAssert(#_EXPR, __FILE__, __LINE__))
