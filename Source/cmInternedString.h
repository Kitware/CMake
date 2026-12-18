/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#pragma once

#include "cmConfigure.h" // IWYU pragma: keep

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace cm {

class InternedStringRegistry;

/** \class InternedString
 * \brief Reference-counted string stored once in an InternedStringRegistry.
 */
class InternedString
{
public:
  using Id = void const*;

  InternedString() noexcept;
  InternedString(InternedString const& other) noexcept;
  InternedString(InternedString&& other) noexcept;
  InternedString& operator=(InternedString const& other) noexcept;
  InternedString& operator=(InternedString&& other) noexcept;
  ~InternedString();

  Id GetId() const noexcept { return this->Entry; }
  explicit operator bool() const noexcept { return this->Entry != nullptr; }
  std::string const& operator*() const noexcept { return this->Entry->Str; }
  std::string const* operator->() const noexcept { return &this->Entry->Str; }

  friend bool operator==(InternedString const& l,
                         InternedString const& r) noexcept
  {
    return l.Entry == r.Entry;
  }
  friend bool operator!=(InternedString const& l,
                         InternedString const& r) noexcept
  {
    return l.Entry != r.Entry;
  }

private:
  friend class InternedStringRegistry;

  struct EntryType
  {
    EntryType(InternedStringRegistry* registry, std::string str)
      : Registry(registry)
      , Str(std::move(str))
    {
    }

    InternedStringRegistry* Registry;
    std::string Str;
    std::size_t References = 0;
  };

  explicit InternedString(EntryType* entry) noexcept;
  void Release() noexcept;

  EntryType* Entry = nullptr;
};

/** \class InternedStringRegistry
 * \brief Store each interned string once.  Not thread-safe.
 */
class InternedStringRegistry
{
public:
  InternedStringRegistry() = default;
  InternedStringRegistry(InternedStringRegistry const&) = delete;
  InternedStringRegistry& operator=(InternedStringRegistry const&) = delete;

  //! Get the interned string equal to str, adding it if needed
  InternedString Intern(std::string_view str);

  //! Find a referenced interned string equal to str without referencing it
  InternedString::Id Find(std::string_view str) const;

  std::size_t Size() const { return this->Entries.size(); }

private:
  friend class InternedString;
  using EntryType = InternedString::EntryType;

  void Reference() noexcept;
  void Unreference() noexcept;

  std::unordered_map<std::string_view, std::unique_ptr<EntryType>> Entries;
  // Entries without references, removed once they are half of all.
  std::size_t Unreferenced = 0;
};

inline InternedString::InternedString() noexcept = default;

inline InternedString::InternedString(EntryType* entry) noexcept
  : Entry(entry)
{
  if (this->Entry && ++this->Entry->References == 1) {
    this->Entry->Registry->Reference();
  }
}

inline InternedString::InternedString(InternedString const& other) noexcept
  : InternedString(other.Entry)
{
}

inline InternedString::InternedString(InternedString&& other) noexcept
  : Entry(other.Entry)
{
  other.Entry = nullptr;
}

inline InternedString& InternedString::operator=(
  InternedString const& other) noexcept
{
  if (this != &other) {
    if (other.Entry && ++other.Entry->References == 1) {
      other.Entry->Registry->Reference();
    }
    this->Release();
    this->Entry = other.Entry;
  }
  return *this;
}

inline InternedString& InternedString::operator=(
  InternedString&& other) noexcept
{
  if (this != &other) {
    this->Release();
    this->Entry = other.Entry;
    other.Entry = nullptr;
  }
  return *this;
}

inline InternedString::~InternedString()
{
  this->Release();
}

inline void InternedString::Release() noexcept
{
  if (this->Entry && --this->Entry->References == 0) {
    this->Entry->Registry->Unreference();
  }
}

}
