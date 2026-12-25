// Puts gettimeofday() on the fake clock.
#pragma once

#include_next <sys/time.h>

int fakeGettimeofday(struct timeval *now, void *zone);
#define gettimeofday fakeGettimeofday
