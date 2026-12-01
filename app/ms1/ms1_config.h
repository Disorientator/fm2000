/* Build-time hooks.  The firmware build defines MS1_AUDIO_CODE as FM1_AUDIO_CODE (SRAM) and
 * MS1_AUDIO_DATA as FM1_AUDIO_DATA; host/browser builds leave them empty. */
#ifndef MS1_CONFIG_H
#define MS1_CONFIG_H
/* FM-1 firmware build: Build.ps1 defines __GCC_PI32V2__.  MS1_FM1 selects the same hooks for host checks. */
#if defined(__GCC_PI32V2__) || defined(MS1_FM1)
#include "fm1.h"
#define MS1_AUDIO_CODE FM1_AUDIO_CODE
#define MS1_AUDIO_DATA FM1_AUDIO_DATA
#endif
/* Control<->audio hand-over flags.  The FM-1 link has no atomic runtime (__sync_* would pull in RTOS irq
 * helpers), so there we use plain volatile accesses with a hardware barrier, as the SDK's own code does. */
#if defined(__GCC_PI32V2__) || defined(MS1_FORCE_VOLATILE)
#ifdef __GCC_PI32V2__
#define MS1_BARRIER() __asm__ volatile("csync" ::: "memory")
#else
#define MS1_BARRIER() __asm__ volatile("" ::: "memory")
#endif
#define MS1_LOAD(x) ({ __typeof__(x) ms1_v_ = *(volatile __typeof__(x) *)&(x); MS1_BARRIER(); ms1_v_; })
#define MS1_STORE(x, v) do { MS1_BARRIER(); *(volatile __typeof__(x) *)&(x) = (v); MS1_BARRIER(); } while (0)
#else
#define MS1_LOAD(x) __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define MS1_STORE(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELEASE)
#endif
/* Optional features (bit 0 effects, 1 motion sequencer, 2 controllers, 3 arpeggiator).  Switchable at run time over MIDI (SysEx cmd 3). */
#ifndef MS1_FEATURES_DEFAULT
#define MS1_FEATURES_DEFAULT 15   /* all on at boot; set to 0 for a safe-mode build (features are then switched on over MIDI, SysEx cmd 3) */
#endif
#ifndef MS1_AUDIO_CODE
#define MS1_AUDIO_CODE
#endif
#ifndef MS1_AUDIO_DATA
#define MS1_AUDIO_DATA
#endif
#ifndef MS1_INLINE
#define MS1_INLINE inline __attribute__((always_inline))
#endif
#ifndef MS1_VOICES
#define MS1_VOICES 4
#endif
#ifndef MS1_CHUNK
#define MS1_CHUNK 16        /* control-rate block (samples) */
#endif
#endif
