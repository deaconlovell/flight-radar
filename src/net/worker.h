#pragma once
#include <Arduino.h>

// Slow network jobs (geocoding, IP location) run in their own task so the UI never stalls.
namespace Worker {
struct Place {
  char name[64];
  float lat, lon;
};
enum class Job : uint8_t { None, Search, Reverse, IpLocate };
enum class Status : uint8_t { Idle, Busy, Done, Error };

void begin();
bool start(Job job, const char* query = "", float lat = 0, float lon = 0);  // false if busy
Status status();
Job job();
uint32_t jobId();            // increments with each new job
const char* error();
int count();
const Place& place(int i);
}  // namespace Worker
