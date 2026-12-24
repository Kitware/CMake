/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */

#include "cmConfigure.h" // IWYU pragma: keep

#include "cmCMakeString.hxx"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <vector>

#include <cmext/string_view>

#include "cmsys/RegularExpression.hxx"

#include "cmCryptoHash.h"
#include "cmGeneratorExpression.h"
#include "cmMakefile.h"
#include "cmPolicies.h"
#include "cmStringAlgorithms.h"
#include "cmStringReplaceHelper.h"
#include "cmSystemTools.h"
#include "cmTimestamp.h"
#include "cmUuid.h"

namespace cm {
bool CMakeString::Compare(CompOperator op, std::string_view other)
{
  switch (op) {
    case CompOperator::EQUAL:
      return *this->Value == other;
    case CompOperator::LESS:
      return *this->Value < other;
    case CompOperator::LESS_EQUAL:
      return *this->Value <= other;
    case CompOperator::GREATER:
      return *this->Value > other;
    case CompOperator::GREATER_EQUAL:
      return *this->Value >= other;
    default:
      return false;
  }
}

CMakeString& CMakeString::Replace(std::string const& matchExpression,
                                  std::string const& replaceExpression,
                                  Regex regex, cmMakefile* makefile)
{
  if (regex == Regex::Yes) {
    if (makefile) {
      makefile->ClearMatches();
    }

    cmStringReplaceHelper replaceHelper(matchExpression, replaceExpression,
                                        makefile);
    if (!replaceHelper.IsReplaceExpressionValid()) {
      throw std::invalid_argument(replaceHelper.GetError());
    }
    if (!replaceHelper.IsRegularExpressionValid()) {
      throw std::invalid_argument(
        cmStrCat("Failed to compile regex \""_s, matchExpression, '"'));
    }

    std ::string output;
    if (!replaceHelper.Replace(*this->Value, output)) {
      throw std::runtime_error(replaceHelper.GetError());
    }
    this->Value = cmValue::Own(std::move(output));
  } else {
    std::string output = *this->Value;
    cmsys::SystemTools::ReplaceString(output, matchExpression,
                                      replaceExpression);
    this->Value = cmValue::Own(std::move(output));
  }

  return *this;
};

cmList CMakeString::Match(std::string const& matchExpression,
                          MatchItems matchItems, cmMakefile* makefile) const
{
  if (makefile) {
    makefile->ClearMatches();
  }

  // Compile the regular expression.
  cmsys::RegularExpression re;
  if (!re.compile(matchExpression)) {
    throw std::invalid_argument(
      cmStrCat("Failed to compile regex \""_s, matchExpression, '"'));
  }

  std::string_view const input = *this->Value;
  cmList output;
  if (matchItems == MatchItems::Once) {
    if (re.find(input.data(), input.size(), 0, 0)) {
      if (makefile) {
        makefile->StoreMatches(re);
      }
      output.push_back(re.match());
    }
  } else {
    unsigned optAnchor = 0;
    if (makefile &&
        makefile->GetPolicyStatus(cmPolicies::CMP0186) != cmPolicies::NEW) {
      optAnchor = cmsys::RegularExpression::BOL_AT_OFFSET;
    }

    // Scan through the input for all matches.
    std::string::size_type base = 0;
    unsigned optNonEmpty = 0;
    while (
      re.find(input.data(), input.size(), base, optAnchor | optNonEmpty)) {
      if (makefile) {
        makefile->ClearMatches();
        makefile->StoreMatches(re);
      }

      output.push_back(re.match());
      base = re.end();

      if (re.start() == this->Value->length()) {
        break;
      }
      if (re.start() == re.end()) {
        optNonEmpty = cmsys::RegularExpression::NONEMPTY_AT_OFFSET;
      } else {
        optNonEmpty = 0;
      }
    }
  }

  return output;
}

CMakeString CMakeString::Substring(long begin, long count) const
{
  if (begin < 0 || static_cast<size_type>(begin) > this->Value->size()) {
    throw std::out_of_range(cmStrCat("begin index: "_s, begin,
                                     " is out of range 0 - "_s,
                                     this->Value->size()));
  }
  if (count < -1) {
    throw std::out_of_range(
      cmStrCat("end index: "_s, count, " should be -1 or greater"_s));
  }

  return this->Value->substr(static_cast<size_type>(begin),
                             count == -1 ? npos
                                         : static_cast<size_type>(count));
}

CMakeString& CMakeString::Strip(StripItems stripItems)
{
  if (stripItems == StripItems::Space) {
    this->Value = cmValue::Own(cmTrimWhitespace(*this->Value));
  } else {
    this->Value = cmValue::Own(cmGeneratorExpression::Preprocess(
      *this->Value, cmGeneratorExpression::StripAllGeneratorExpressions));
  }

  return *this;
}

CMakeString& CMakeString::Repeat(size_type count)
{
  switch (this->Size()) {
    case 0u:
      // Nothing to do for zero length input strings
      break;
    case 1u:
      // NOTE If the string to repeat consists of the only character,
      // use the appropriate constructor.
      this->Value = cmValue::Own(std::string(count, (*this->Value)[0]));
      break;
    default:
      std::string result;
      auto size = this->Size();

      result.reserve(size * count);
      for (auto i = 0u; i < count; ++i) {
        result.insert(i * size, this->Value->c_str(), size);
      }
      this->Value = cmValue::Own(std::move(result));
      break;
  }
  return *this;
}

CMakeString& CMakeString::Quote(QuoteItems)
{
  std ::string output;
  // Escape all regex special characters
  cmStringReplaceHelper replaceHelper("([][()+*^.$?|\\\\])", R"(\\\1)");
  if (!replaceHelper.Replace(*this->Value, output)) {
    throw std::runtime_error(replaceHelper.GetError());
  }

  this->Value = cmValue::Own(std::move(output));
  return *this;
}

CMakeString& CMakeString::Hash(std::string_view hashAlgorithm)
{
  std::unique_ptr<cmCryptoHash> hash(cmCryptoHash::New(hashAlgorithm));
  if (hash) {
    this->Value = cmValue::Own(hash->HashString(*this->Value));
    return *this;
  }

  throw std::invalid_argument(
    cmStrCat(hashAlgorithm, ": invalid hash algorithm."_s));
}

CMakeString& CMakeString::FromASCII(string_range codes)
{
  std::string output;
  output.reserve(codes.size());

  for (auto const& code : codes) {
    try {
      auto ch = std::stoi(code);
      if (ch > 0 && ch < 256) {
        output += static_cast<char>(ch);
      } else {
        throw std::invalid_argument(
          cmStrCat("Character with code "_s, code, " does not exist."_s));
      }
    } catch (...) {
      throw std::invalid_argument(
        cmStrCat("Character with code "_s, code, " does not exist."_s));
    }
  }
  this->Value = cmValue::Own(std::move(output));
  return *this;
}

CMakeString& CMakeString::ToHexadecimal(std::string_view str)
{
  std::string output(str.size() * 2, ' ');
  std::string::size_type hexIndex = 0;

  for (auto const& c : str) {
    std::snprintf(&output[hexIndex], 3, "%.2x", static_cast<unsigned char>(c));
    hexIndex += 2;
  }
  this->Value = cmValue::Own(std::move(output));
  return *this;
}

std::string_view const CMakeString::RandomDefaultAlphabet{
  "qwertyuiopasdfghjklzxcvbnm"
  "QWERTYUIOPASDFGHJKLZXCVBNM"
  "0123456789"
};
bool CMakeString::Seeded = false;

CMakeString& CMakeString::Random(unsigned int seed, std::size_t length,
                                 std::string_view alphabet)
{
  if (alphabet.empty()) {
    alphabet = RandomDefaultAlphabet;
  }

  if (length < 1) {
    throw std::out_of_range("Invoked with bad length.");
  }

  if (!CMakeString::Seeded) {
    CMakeString::Seeded = true;
    std::srand(seed);
  }

  double alphabetSize = static_cast<double>(alphabet.size());
  std::vector<char> result;
  result.reserve(length + 1);

  for (std::size_t i = 0; i < length; i++) {
    auto index = static_cast<std::string::size_type>(
      alphabetSize * std::rand() / (RAND_MAX + 1.0));
    result.push_back(alphabet[index]);
  }
  result.push_back(0);

  this->Value = cmValue::Own(std::string(result.data()));
  return *this;
}

CMakeString& CMakeString::Timestamp(std::string_view format, UTC utc)
{
  cmTimestamp timestamp;
  this->Value = cmValue::Own(timestamp.CurrentTime(format, utc == UTC::Yes));
  return *this;
}

CMakeString& CMakeString::UUID(std::string_view nameSpace,
                               std::string_view name, UUIDType type,
                               Case uuidCase)
{
#if !defined(CMAKE_BOOTSTRAP)
  cmUuid uuidGenerator;
  std::vector<unsigned char> uuidNamespace;
  std::string uuid;

  if (!uuidGenerator.StringToBinary(nameSpace, uuidNamespace)) {
    throw std::invalid_argument("malformed NAMESPACE UUID");
  }

  if (type == UUIDType::MD5) {
    uuid = uuidGenerator.FromMd5(uuidNamespace, name);
  } else if (type == UUIDType::SHA1) {
    uuid = uuidGenerator.FromSha1(uuidNamespace, name);
  }

  if (uuid.empty()) {
    throw std::runtime_error("generation failed");
  }

  if (uuidCase == Case::Upper) {
    uuid = cmSystemTools::UpperCase(uuid);
  }

  this->Value = cmValue::Own(std::move(uuid));
  return *this;
#else
  throw std::runtime_error("not available during bootstrap");
#endif
}

}
