#ifndef SIMPLE_DART_SRC_COMMAND_LINE_HPP
#define SIMPLE_DART_SRC_COMMAND_LINE_HPP

#include <optional>

#include "tools/config.hpp"

namespace dart
{
std::optional<Config> load_command_line_config(int argc, char * argv[]);
}  // namespace dart

#endif  // SIMPLE_DART_SRC_COMMAND_LINE_HPP
