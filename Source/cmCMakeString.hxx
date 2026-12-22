/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */

#pragma once

#include "cmConfigure.h" // IWYU pragma: keep

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "cmList.h"
#include "cmRange.h"
#include "cmStringAlgorithms.h"
#include "cmSystemTools.h"
#include "cmValue.h"

class cmMakefile;

//
// Class offering various string operations which is used by
// * CMake string() command
// * $<STRING> generator expression
//

namespace cm {

class CMakeString
{
public:
  using size_type = std::string::size_type;
  static auto const npos = std::string::npos;

  using string_range = cmRange<std::vector<std::string>::const_iterator>;

  CMakeString(std::string const& str)
    : Value(cmValue::Borrow(str))
  {
  }
  CMakeString(std::string&& str)
    : Value(cmValue::Own(std::move(str)))
  {
  }
  CMakeString(cmValue const& value)
    : Value(value)
  {
  }
  CMakeString(cmValue&& value)
    : Value(std::move(value))
  {
  }
  CMakeString(string_range range,
              std::string_view separator = std::string_view{})
    : Value(cmValue::Own(cmJoin(range, separator)))
  {
  }

  CMakeString() = default;
  CMakeString(CMakeString const&) = default;
  CMakeString(CMakeString&&) = default;

  CMakeString& operator=(CMakeString const& string)
  {
    if (this != &string) {
      this->Value = string.Value;
    }
    return *this;
  }
  CMakeString& operator=(CMakeString&& string) noexcept
  {
    if (this != &string) {
      this->Value = std::move(string.Value);
    }
    return *this;
  }

  // conversions
  operator cmValue const&() const noexcept { return this->Value; }

  std::string_view View() const noexcept { return *this->Value; }
  operator std::string const&() { return *this->Value; }

  size_type Size() const { return this->Value->size(); }
  size_type Length() const { return this->Value->size(); }

  enum class CompOperator
  {
    EQUAL,
    LESS,
    LESS_EQUAL,
    GREATER,
    GREATER_EQUAL
  };
  bool Compare(CompOperator op, std::string_view other);

  enum class FindFrom
  {
    Begin,
    End
  };
  size_type Find(std::string_view substring,
                 FindFrom from = FindFrom::Begin) const
  {
    return from == FindFrom::Begin ? this->Value->find(substring)
                                   : this->Value->rfind(substring);
  }

  enum class Regex
  {
    No,
    Yes
  };
  // Throw std::invalid_argument if regular expression is invalid
  //       std::runtime_error if replacement failed
  CMakeString& Replace(std::string const& matchExpression,
                       std::string const& replaceExpression,
                       Regex regex = Regex::No,
                       cmMakefile* makefile = nullptr);

  enum class MatchItems
  {
    Once,
    All
  };
  // Throw std::invalid_argument if regular expression is invalid
  cmList Match(std::string const& matchExpression,
               MatchItems matchItems = MatchItems::Once,
               cmMakefile* makefile = nullptr) const;

  CMakeString& Append(std::string_view str)
  {
    std::string value{ *this->Value };
    value.append(str);
    this->Value = cmValue::Own(std::move(value));

    return *this;
  }
  CMakeString& Append(string_range range)
  {
    this->Append(cmJoin(range, {}));
    return *this;
  }
  CMakeString& Prepend(std::string_view str)
  {
    std::string value{ *this->Value };
    value.insert(0, str);
    this->Value = cmValue::Own(std::move(value));

    return *this;
  }
  CMakeString& Prepend(string_range range)
  {
    this->Prepend(cmJoin(range, {}));
    return *this;
  }

  CMakeString& ToLower()
  {
    this->Value = cmValue::Own(cmSystemTools::LowerCase(*this->Value));
    return *this;
  }
  CMakeString& ToLower(std::string_view str)
  {
    this->Value = cmValue::Own(cmSystemTools::LowerCase(str));
    return *this;
  }
  CMakeString& ToUpper()
  {
    this->Value = cmValue::Own(cmSystemTools::UpperCase(*this->Value));
    return *this;
  }
  CMakeString& ToUpper(std::string_view str)
  {
    this->Value = cmValue::Own(cmSystemTools::UpperCase(str));
    return *this;
  }

  // Throw std::out_of_range if pos or count are outside of the expected range
  CMakeString Substring(long pos = 0, long count = -1) const;

  enum class StripItems
  {
    Space,
    Genex
  };
  CMakeString& Strip(StripItems stripItems = StripItems::Space);

  // Throw std::runtime_error  if quoting string failed
  enum class QuoteItems
  {
    Regex
  };
  CMakeString& Quote(QuoteItems quoteItems = QuoteItems::Regex);

  CMakeString& Repeat(size_type count);

  // Throw std::invalid_argument if the hash algorithm is invalid
  CMakeString& Hash(std::string_view hashAlgorithm);

  // Throw std::invalid_argument if one of the codes is invalid
  CMakeString& FromASCII(string_range codes);
  CMakeString& ToHexadecimal() { return this->ToHexadecimal(*this->Value); }
  CMakeString& ToHexadecimal(std::string_view str);

  CMakeString& MakeCIdentifier()
  {
    this->Value = cmValue::Own(cmSystemTools::MakeCidentifier(*this->Value));
    return *this;
  }
  CMakeString& MakeCIdentifier(std::string const& str)
  {
    this->Value = cmValue::Own(cmSystemTools::MakeCidentifier(str));
    return *this;
  }

  static std::string_view const RandomDefaultAlphabet;
  // Throw std::invalid_argument if the alphabet is invalid
  //       std::out_of_range if length is outside valid range
  CMakeString& Random(std::size_t length = 5,
                      std::string_view alphabet = RandomDefaultAlphabet)
  {
    return this->Random(cmSystemTools::RandomSeed(), length, alphabet);
  }
  CMakeString& Random(unsigned int seed, std::size_t length = 5,
                      std::string_view alphabet = RandomDefaultAlphabet);

  enum class UTC
  {
    No,
    Yes
  };
  CMakeString& Timestamp(std::string_view format, UTC utc = UTC::No);

  enum class UUIDType
  {
    MD5,
    SHA1
  };
  enum class Case
  {
    Lower,
    Upper
  };
  // Throw std::invalid_argument if namespace or the type are invalid
  //       std::runtime_error if the UUID cannot be generated
  CMakeString& UUID(std::string_view nameSpace, std::string_view name,
                    UUIDType type, Case uuidCase = Case::Lower);

private:
  static bool Seeded;
  cmValue Value;
};
}
