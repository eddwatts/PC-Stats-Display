#pragma once
#include <stdint.h>
namespace pcstats {
enum class RestartDecision { Wait, Cancel, Proceed };
// Allow the HTTP acknowledgement/USB CDC response to leave before reboot.
// Never proceed if a recording is still pending at the deadline.
inline RestartDecision restartDecision(uint32_t elapsed, unsigned pending, bool bootloader) {
  if (pending) return elapsed >= 15000u ? RestartDecision::Cancel : RestartDecision::Wait;
  return bootloader && elapsed < 1000u ? RestartDecision::Wait : RestartDecision::Proceed;
}
}
