/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#include "cmDefinitions.h"

#include <cassert>
#include <string_view>
#include <unordered_set>
#include <utility>

#include <cmext/algorithm>

void cmDefinitions::SetInternal(std::string_view key,
                                std::shared_ptr<std::string const> value)
{
  cm::InternedString name = this->Names->Intern(key);
  auto const i = this->Map.try_emplace(name.GetId());
  Def& def = i.first->second;
  if (i.second) {
    def.Key = std::move(name);
  }
  def.Value = std::move(value);
}

cmDefinitions::Def const& cmDefinitions::GetInternal(std::string_view key,
                                                     cm::InternedString::Id id,
                                                     StackIter begin,
                                                     StackIter end,
                                                     Lowering lowering)
{
  assert(begin != end);
  // Look for a binding in the current scope.
  {
    auto it = begin->Map.find(id);
    if (it != begin->Map.end()) {
      return it->second;
    }
  }
  // No binding in the current scope.  Try the parent scope.
  StackIter it = begin;
  ++it;
  if (it == end) {
    // No parent scope.  This binding does not exist.
    static Def const noDef{};
    return noDef;
  }
  // Look for a binding in the parent scope.
  Def const& parentDef =
    cmDefinitions::GetInternal(key, id, it, end, lowering);
  if (lowering == Lowering::Yes) {
    // Lower the binding to the current scope explicitly, even if unset.
    Def def{ parentDef.Key ? parentDef.Key : begin->Names->Intern(key),
             parentDef.Value };
    return begin->Map.emplace(id, std::move(def)).first->second;
  }
  // Return the binding from the parent scope.
  return parentDef;
}

cmValue cmDefinitions::Get(std::string_view key, StackIter begin,
                           StackIter end)
{
  cm::InternedString::Id const id = begin->Names->Find(key);
  if (!id) {
    return nullptr;
  }
  Def const& def =
    cmDefinitions::GetInternal(key, id, begin, end, Lowering::No);
  return def.Value ? cmValue::Share(def.Value) : nullptr;
}

void cmDefinitions::Lower(std::string_view key, StackIter begin, StackIter end)
{
  cm::InternedString const name = begin->Names->Intern(key);
  cmDefinitions::GetInternal(key, name.GetId(), begin, end, Lowering::Yes);
}

bool cmDefinitions::HasKey(std::string_view key, StackIter begin,
                           StackIter end)
{
  cm::InternedString::Id const id = begin->Names->Find(key);
  if (!id) {
    return false;
  }
  for (StackIter it = begin; it != end; ++it) {
    if (cm::contains(it->Map, id)) {
      return true;
    }
  }
  return false;
}

cmDefinitions cmDefinitions::MakeClosure(StackIter begin, StackIter end)
{
  cmDefinitions closure(*begin->Names);
  std::unordered_set<cm::InternedString::Id> undefined;
  for (StackIter it = begin; it != end; ++it) {
    // Consider local definitions.
    for (auto const& mi : it->Map) {
      // Use this key if it is not already set or unset.
      if (!cm::contains(closure.Map, mi.first) &&
          !cm::contains(undefined, mi.first)) {
        if (mi.second.Value) {
          closure.Map.insert(mi);
        } else {
          undefined.emplace(mi.first);
        }
      }
    }
  }
  return closure;
}

std::vector<std::string> cmDefinitions::ClosureKeys(StackIter begin,
                                                    StackIter end,
                                                    UnsetKeys unsetKeys)
{
  std::vector<std::string> defined;
  std::unordered_set<cm::InternedString::Id> bound;

  for (StackIter it = begin; it != end; ++it) {
    defined.reserve(defined.size() + it->Map.size());
    for (auto const& mi : it->Map) {
      // Use this key if it is not already set or unset.
      if (bound.emplace(mi.first).second &&
          (unsetKeys == UnsetKeys::Include || mi.second.Value)) {
        defined.emplace_back(*mi.second.Key);
      }
    }
  }

  return defined;
}

void cmDefinitions::Set(std::string_view key, std::string value)
{
  this->SetInternal(key,
                    std::make_shared<std::string const>(std::move(value)));
}

void cmDefinitions::Unset(std::string_view key)
{
  this->SetInternal(key, {});
}
