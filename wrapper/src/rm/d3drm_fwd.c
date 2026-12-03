/* d3drm.dll: only forwards its exports to our ddraw.dll, where the Retained Mode lives (src/rm), so both share one
   log and one set of settings. */
#include <windows.h>

#pragma comment(linker, "/export:Direct3DRMCreate=ddraw.RM_Direct3DRMCreate")
#pragma comment(linker, "/export:D3DRMVectorCrossProduct=ddraw.RM_D3DRMVectorCrossProduct")
#pragma comment(linker, "/export:D3DRMVectorRotate=ddraw.RM_D3DRMVectorRotate")
#pragma comment(linker, "/export:D3DRMVectorNormalize=ddraw.RM_D3DRMVectorNormalize")
#pragma comment(linker, "/export:D3DRMVectorDotProduct=ddraw.RM_D3DRMVectorDotProduct")
#pragma comment(linker, "/export:D3DRMVectorModulus=ddraw.RM_D3DRMVectorModulus")

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, void *reserved) { return TRUE; }
