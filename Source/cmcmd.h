/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#pragma once

#include "cmConfigure.h" // IWYU pragma: keep

#include <optional>
#include <string>
#include <vector>

namespace cm::StdIo {
class Console;
}

namespace cmcmd {
/**
 * Execute commands during the build process. Supports options such
 * as echo, remove file etc.
 */
int ExecuteCMakeCommand(std::vector<std::string> args,
                        std::optional<cm::StdIo::Console> console);
}
