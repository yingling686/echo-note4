#pragma once
#include <cstdint>
namespace power {
struct Status { int percent = -1; int voltage_mv = 0; bool charging = false; bool full = false; };
void StartIndicator();
Status Read();
bool External();
bool CableSignal();
int Nap(int64_t ms);
bool NightSleep(int seconds);
void RestoreWakePins();
}  // namespace power
