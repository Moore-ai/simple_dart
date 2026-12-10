#include "exiter.hpp"

#include <csignal>

namespace dart
{
namespace
{
volatile std::sig_atomic_t interrupted = 0;
void on_signal(int) { interrupted = 1; }
}  // namespace

Exiter::Exiter()
{
  std::signal(SIGINT, on_signal);
  std::signal(SIGTERM, on_signal);
}

bool Exiter::exit() const { return interrupted != 0; }
}  // namespace dart
