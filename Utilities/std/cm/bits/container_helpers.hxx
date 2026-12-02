// -*-c++-*-
// vim: set ft=cpp:

/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */

#pragma once

#include <iterator> // IWYU pragma: keep

#if __cplusplus < 202002L || defined(_MSVC_LANG) && _MSVC_LANG < 202002L
#  include <cstddef>
#  include <type_traits>
#endif

namespace cm {

using std::begin;
using std::end;

#if __cplusplus < 202002L || defined(_MSVC_LANG) && _MSVC_LANG < 202002L

template <typename C>
inline constexpr auto ssize(C const& c)
  -> std::common_type_t<std::ptrdiff_t, std::make_signed_t<decltype(c.size())>>
{
  using signed_type = std::make_signed_t<decltype(c.size())>;
  using result_type = std::common_type_t<std::ptrdiff_t, signed_type>;

  return static_cast<result_type>(c.size());
}

template <typename T, std::ptrdiff_t N>
inline constexpr std::ptrdiff_t ssize(T const (&)[N]) noexcept
{
  return N;
}

#else

using std::ssize;

#endif

} // namespace cm
