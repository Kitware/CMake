/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#include "cmInternedString.h"

namespace cm {

InternedString InternedStringRegistry::Intern(std::string_view str)
{
  auto it = this->Entries.find(str);
  if (it == this->Entries.end()) {
    auto entry = std::make_unique<EntryType>(this, std::string(str));
    it = this->Entries.emplace(entry->Str, std::move(entry)).first;
    ++this->Unreferenced;
  }
  return InternedString(it->second.get());
}

InternedString::Id InternedStringRegistry::Find(std::string_view str) const
{
  auto it = this->Entries.find(str);
  if (it == this->Entries.end() || it->second->References == 0) {
    return nullptr;
  }
  return it->second.get();
}

void InternedStringRegistry::Reference() noexcept
{
  --this->Unreferenced;
}

void InternedStringRegistry::Unreference() noexcept
{
  ++this->Unreferenced;
  if (this->Unreferenced * 2 < this->Entries.size()) {
    return;
  }
  for (auto it = this->Entries.begin(); it != this->Entries.end();) {
    if (it->second->References == 0) {
      it = this->Entries.erase(it);
    } else {
      ++it;
    }
  }
  this->Unreferenced = 0;
}

}
