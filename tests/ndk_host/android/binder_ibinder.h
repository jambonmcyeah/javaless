#pragma once

/* Host-only ownership shim, never used with a platform AIBinder. The Parcel
 * adapter stores genuine android::IBinder objects; this wrapper only represents
 * the NDK strong-reference ownership contract for lifecycle tests. */
typedef struct AIBinder AIBinder;

#ifdef __cplusplus
extern "C" {
void AIBinder_incStrong(AIBinder*) noexcept;
void AIBinder_decStrong(AIBinder*) noexcept;
}
#else
void AIBinder_incStrong(AIBinder*);
void AIBinder_decStrong(AIBinder*);
#endif
