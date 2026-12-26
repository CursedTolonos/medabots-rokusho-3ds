// The speed test's side towards main.c. In the other builds the calls are empty.
#ifndef GUARD_SPEED_TEST_H
#define GUARD_SPEED_TEST_H

#include <stdbool.h>
#include <stdint.h>

#ifdef SPEED_TEST
#define SPEED_TESTING 1
void speed_slow_down(void); // measures the console at its full speed first
void speed_stay_slow(void); // after the HOME Menu
uint64_t speed_now(void);
void speed_loaded(uint64_t since);
double speed_times_slower(int kind); // 0 calculating, 1 memory
void speed_waited(uint64_t since);
void speed_frame(uint64_t busy, bool drawn, bool count);
void speed_write(const char *path, const char *version, unsigned sound_gaps);
#else
#define SPEED_TESTING 0
#define speed_slow_down()
#define speed_stay_slow()
#define speed_now() 0
#define speed_loaded(since) (void)(since)
#define speed_times_slower(kind) 1.0
#define speed_waited(since) (void)(since)
#define speed_frame(busy, drawn, count)
#define speed_write(path, version, sound_gaps)
#endif

#endif
