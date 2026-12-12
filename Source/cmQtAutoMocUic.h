/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#pragma once

#include "cmConfigure.h" // IWYU pragma: keep

#include <string_view>

/**
 * Process AUTOMOC and AUTOUIC
 * @return true on success
 */
bool cmQtAutoMocUic(std::string_view infoFile, std::string_view config,
                    std::string_view executableConfig);
