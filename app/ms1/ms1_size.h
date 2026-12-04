/* Control-task code (screen, buttons, storage, arpeggiator) is built for size: MS1_SZ marks a function "minsize".
 * Set MS1_SIZE to 0 to build that code at full speed again.  Audio code never uses it.
 * (The pi32 clang 4.0.1 has no `#pragma clang attribute`, so the marker is written on each function.) */
#pragma once
#ifndef MS1_SIZE
#define MS1_SIZE 1
#endif
#if MS1_SIZE && defined(__clang__)
#define MS1_SZ __attribute__((minsize))
#else
#define MS1_SZ
#endif
