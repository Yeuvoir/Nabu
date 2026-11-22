 
 
#include "candidates/othello_native/common.h"
namespace othello_native {
std::string human(uint64_t value) { return std::to_string(value); }
int Clocker::currentLevel = 0;
std::list<Counter> Counter::counters;
TeeOstream diagnostic_stream;
Clocker diagnostic_root("othello", &diagnostic_stream);
std::string Counter::pad() const {
  std::string result;
  for (int i=0; i<Clocker::currentLevel; ++i) result += "| ";
  return result + "  ";
}
}
