/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#pragma once

#include "cmConfigure.h" // IWYU pragma: keep

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "cmConstStack.h"

namespace cm {
enum class PackageDomain;
}

/**
 * This data represents the actual contents of find_package
 * <PACKAGE>-Config.cmake or <PACKAGE>.cps file, and not what is passed
 * to the find_package command. They can be the same, but it is not guaranteed.
 */

class cmPackageInformation
{
public:
  std::optional<std::string> Directory;
  std::optional<std::string> Version;
  std::optional<std::string> Description;
  std::optional<std::string> License;
  std::optional<std::string> Website;
  std::optional<std::string> PackageUrl;
  std::set<std::string> Components;
  std::vector<cm::PackageDomain> Domains;
};

/**
 * Represents one call to find_package.
 */
class cmFindPackageCall
{
public:
  std::string const Name;
  std::shared_ptr<cmPackageInformation const> PackageInfo;
  unsigned int Index;
};

/**
 * Represents a stack of find_package calls with efficient value semantics.
 */
class cmFindPackageStack
  : public cmConstStack<cmFindPackageCall, cmFindPackageStack>
{
  using cmConstStack::cmConstStack;
  friend class cmConstStack<cmFindPackageCall, cmFindPackageStack>;
};
#ifndef cmFindPackageStack_cxx
extern template class cmConstStack<cmFindPackageCall, cmFindPackageStack>;
#endif
