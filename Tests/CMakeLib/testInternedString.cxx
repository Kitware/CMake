/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */

#include <string>
#include <utility>
#include <vector>

#include "cmInternedString.h"

#include "testCommon.h"

namespace {

bool testIntern()
{
  std::cout << "testIntern()\n";
  cm::InternedStringRegistry registry;
  ASSERT_TRUE(!registry.Find("a"));

  cm::InternedString a = registry.Intern("a");
  cm::InternedString b = registry.Intern("b");
  ASSERT_TRUE(a);
  ASSERT_EQUAL(*a, "a");
  ASSERT_TRUE(a != b);
  ASSERT_TRUE(registry.Intern("a") == a);
  ASSERT_TRUE(registry.Find("a") == a.GetId());
  ASSERT_TRUE(!registry.Find("c"));
  ASSERT_TRUE(!cm::InternedString());

  cm::InternedString c = a;
  ASSERT_TRUE(c == a);
  cm::InternedString d = std::move(c);
  ASSERT_TRUE(d == a);
  d = b;
  ASSERT_TRUE(d == b);
  ASSERT_EQUAL(registry.Size(), 2);

  {
    cm::InternedString const unused = registry.Intern("unused");
  }
  ASSERT_TRUE(!registry.Find("unused"));
  return true;
}

bool testExpire()
{
  std::cout << "testExpire()\n";
  cm::InternedStringRegistry registry;
  cm::InternedString const kept = registry.Intern("kept");
  {
    std::vector<cm::InternedString> names;
    names.reserve(2000);
    for (int i = 0; i < 2000; ++i) {
      names.push_back(registry.Intern(std::to_string(i)));
    }
    ASSERT_EQUAL(registry.Size(), 2001);
  }
  ASSERT_TRUE(registry.Size() < 1000);
  ASSERT_TRUE(registry.Find("kept") == kept.GetId());
  ASSERT_EQUAL(*kept, "kept");
  return true;
}

}

int testInternedString(int /*unused*/, char* /*unused*/[])
{
  return runTests({ testIntern, testExpire });
}
