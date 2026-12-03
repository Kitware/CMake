/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#include "cmPropertyMap.h"

#include <algorithm>
#include <utility>

#include "cmStringAlgorithms.h"

void cmPropertyMap::Clear()
{
  this->Map.clear();
}

void cmPropertyMap::SetProperty(std::string const& name, cmValue value)
{
  if (!value) {
    this->Map.erase(name);
    return;
  }

  auto i = this->Map.find(name);
  if (i != this->Map.end()) {
    i->second.Value = std::make_shared<std::string const>(*value);
    return;
  }

  Entry entry{ std::make_shared<std::string const>(name),
               std::make_shared<std::string const>(*value) };
  this->Map.emplace(*entry.Name, std::move(entry));
}

void cmPropertyMap::AppendProperty(std::string const& name,
                                   std::string const& value, bool asString)
{
  // Skip if nothing to append.
  if (value.empty()) {
    return;
  }

  auto i = this->Map.find(name);
  if (i != this->Map.end()) {
    if (i->second.Value->empty()) {
      i->second.Value = std::make_shared<std::string const>(value);
    } else {
      i->second.Value = std::make_shared<std::string const>(
        asString ? cmStrCat(*i->second.Value, value)
                 : cmStrCat(*i->second.Value, ';', value));
    }
  } else {
    Entry entry{ std::make_shared<std::string const>(name),
                 std::make_shared<std::string const>(value) };
    this->Map.emplace(*entry.Name, std::move(entry));
  }
}

void cmPropertyMap::RemoveProperty(std::string const& name)
{
  this->Map.erase(name);
}

cmValue cmPropertyMap::GetPropertyValue(std::string const& name) const
{
  auto it = this->Map.find(name);
  if (it != this->Map.end()) {
    return cmValue(it->second.Value.get());
  }
  return nullptr;
}

std::vector<std::string> cmPropertyMap::GetKeys() const
{
  std::vector<std::string> keyList;
  keyList.reserve(this->Map.size());
  for (auto const& item : this->Map) {
    keyList.emplace_back(item.first);
  }
  std::sort(keyList.begin(), keyList.end());
  return keyList;
}

std::vector<std::pair<std::string, std::string>> cmPropertyMap::GetList() const
{
  using StringPair = std::pair<std::string, std::string>;
  std::vector<StringPair> kvList;
  kvList.reserve(this->Map.size());
  for (auto const& item : this->Map) {
    kvList.emplace_back(item.first, *item.second.Value);
  }
  std::sort(kvList.begin(), kvList.end(),
            [](StringPair const& a, StringPair const& b) {
              return a.first < b.first;
            });
  return kvList;
}
