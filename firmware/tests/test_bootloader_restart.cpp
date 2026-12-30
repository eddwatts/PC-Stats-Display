#include "bootloader_restart.h"
#include <cassert>
#include <cstdio>
using pcstats::RestartDecision;
using pcstats::restartDecision;
int main(){
  assert(restartDecision(0,0,true)==RestartDecision::Wait);
  assert(restartDecision(999,0,true)==RestartDecision::Wait);
  assert(restartDecision(1000,0,true)==RestartDecision::Proceed);
  assert(restartDecision(14999,1,true)==RestartDecision::Wait);
  assert(restartDecision(15000,1,true)==RestartDecision::Cancel);
  assert(restartDecision(15000,0,true)==RestartDecision::Proceed);
  assert(restartDecision(0,0,false)==RestartDecision::Proceed);
  assert(restartDecision(15000,1,false)==RestartDecision::Cancel);
  puts("PASS restart policy: drain, acknowledge, cancel safely, existing restart behavior");
}
