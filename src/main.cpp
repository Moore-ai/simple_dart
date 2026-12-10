#include <exception>
#include <iostream>

#include "command_line.hpp"
#include "runtime.hpp"

int main(int argc, char * argv[])
{
  try {
    const auto config = dart::load_command_line_config(argc, argv);
    if (!config) {
      return 0;
    }
    return dart::run(*config);
  } catch (const std::exception & e) {
    std::cerr << "simple_dart: " << e.what() << '\n';
    return 1;
  }
}
