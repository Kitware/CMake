/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#pragma once

#include <optional>
#include <string>

namespace Json {
class Value;
}

std::optional<Json::Value> cmParsePlist(std::string const& filename);
