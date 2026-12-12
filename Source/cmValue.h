/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#pragma once

#include "cmConfigure.h" // IWYU pragma: keep

#include <cstddef>
#include <iosfwd>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include <cm/bits/constexpr.hxx>

/** \class cmValue
 * \brief Represent a string or null value.  Intended for use on the stack.
 *
 * This is intended for function return values, local variables, and function
 * arguments.  Do not store this in a structure or in a heap-allocated object.
 *
 * An instance may have one of the following states:
 *
 * - Null: References no string.
 *   Constructed by default and nullptr constructors.
 *   Dereferences to an empty std::string.
 *
 * - Borrowed: References a std::string that outlives the instance.
 *   Constructed by cmValue::Borrow.
 *
 * - Shared: References an immutable std::string held by a shared_ptr.
 *   Constructed by cmValue::Share or cmValue::Own.
 */
class cmValue
{
  struct CannotBorrowRValue;
  struct CannotOwnLValue;

public:
  static cmValue True;
  static cmValue False;

  cmValue() noexcept = default;
  cmValue(std::nullptr_t) noexcept {}
  cmValue(cmValue&& other) noexcept = default;
  cmValue(cmValue const& other) noexcept = default;

  cmValue& operator=(cmValue&& other) noexcept = default;
  cmValue& operator=(cmValue const& other) noexcept = default;
  cmValue& operator=(std::nullptr_t) noexcept
  {
    this->Value = nullptr;
    return *this;
  }

  /** Construct an instance that borrows the given string.
      The string must outlive the instance and all copies.  */
  static cmValue Borrow(std::string const& value) noexcept
  {
    return cmValue(value);
  }
  static CannotBorrowRValue Borrow(std::string&&) = delete;

  /** Construct an instance that takes ownership of the given string.  */
  static cmValue Own(std::string&& value) noexcept
  {
    return cmValue(std::move(value));
  }
  static CannotOwnLValue Own(std::string const&) = delete;

  /** Construct an instance that shares a string with the caller.  */
  static cmValue Share(std::shared_ptr<std::string const> value) noexcept
  {
    return cmValue(std::move(value));
  }

  /** Return the value's string, if any.  */
  std::shared_ptr<std::string const> Share() const
  {
    if (this->Owned) {
      return this->Owned;
    }
    if (this->Value) {
      return std::make_shared<std::string const>(*this->Value);
    }
    return {};
  }

  constexpr std::string const* Get() const noexcept { return this->Value; }
  CONSTEXPR_CXX20 char const* GetCStr() const noexcept
  {
    return this->Value ? this->Value->c_str() : nullptr;
  }

  std::string const* operator->() const noexcept
  {
    return this->Value ? this->Value : &cmValue::Empty;
  }
  std::string const& operator*() const noexcept
  {
    return this->Value ? *this->Value : cmValue::Empty;
  }

  constexpr explicit operator bool() const noexcept
  {
    return this->Value != nullptr;
  }
  operator std::string const&() const noexcept { return this->operator*(); }
  explicit operator std::string_view() const noexcept
  {
    return this->operator*();
  }

  /**
   * Does the value indicate a true or ON value?
   */
  bool IsOn() const noexcept
  {
    return this->Value && cmValue::IsOn(std::string_view(*this->Value));
  }
  /**
   * Does the value indicate a false or off value ? Note that this is
   * not the same as !IsOn(...) because there are a number of
   * ambiguous values such as "/usr/local/bin" a path will result in
   * IsOn and IsOff both returning false. Note that the special path
   * NOTFOUND, *-NOTFOUND or IGNORE will cause IsOff to return true.
   */
  bool IsOff() const noexcept
  {
    return !this->Value || cmValue::IsOff(std::string_view(*this->Value));
  }
  /** Return true if value is NOTFOUND or ends in -NOTFOUND.  */
  bool IsNOTFOUND() const noexcept
  {
    return this->Value && cmValue::IsNOTFOUND(std::string_view(*this->Value));
  }
  CONSTEXPR_CXX20 bool IsEmpty() const noexcept
  {
    return !this->Value || this->Value->empty();
  }

  /**
   * Does a string indicates that CMake/CPack/CTest internally
   *  forced this value. This is not the same as On, but this
   * may be considered as "internally switched on".
   */
  bool IsInternallyOn() const noexcept
  {
    return this->Value &&
      cmValue::IsInternallyOn(std::string_view(*this->Value));
  }

  bool IsSet() const noexcept
  {
    return !this->IsEmpty() && !this->IsNOTFOUND();
  }

  /**
   * Does a string indicate a true or ON value?
   */
  static bool IsOn(char const* value) noexcept
  {
    return value && IsOn(std::string_view(value));
  }
  static bool IsOn(std::string_view) noexcept;

  /**
   * Compare method has same semantic as std::optional::compare
   */
  int Compare(cmValue value) const noexcept;
  int Compare(std::string_view value) const noexcept;

  /**
   * Does a string indicate a false or off value ? Note that this is
   * not the same as !IsOn(...) because there are a number of
   * ambiguous values such as "/usr/local/bin" a path will result in
   * IsOn and IsOff both returning false. Note that the special path
   * NOTFOUND, *-NOTFOUND or IGNORE will cause IsOff to return true.
   */
  static bool IsOff(char const* value) noexcept
  {
    return !value || IsOff(std::string_view(value));
  }
  static bool IsOff(std::string_view) noexcept;

  /** Return true if value is NOTFOUND or ends in -NOTFOUND.  */
  static bool IsNOTFOUND(char const* value) noexcept
  {
    return !value || IsNOTFOUND(std::string_view(value));
  }
  static bool IsNOTFOUND(std::string_view) noexcept;

  static constexpr bool IsEmpty(char const* value) noexcept
  {
    return !value || *value == '\0';
  }
  static constexpr bool IsEmpty(std::string_view value) noexcept
  {
    return value.empty();
  }

  /**
   * Does a string indicates that CMake/CPack/CTest internally
   * forced this value. This is not the same as On, but this
   * may be considered as "internally switched on".
   */
  static bool IsInternallyOn(char const* value) noexcept
  {
    return value && IsInternallyOn(std::string_view(value));
  }
  static bool IsInternallyOn(std::string_view) noexcept;

private:
  // Private constructor for Borrow.  Do not make public.
  explicit cmValue(std::string const& value) noexcept
    : Value(&value)
  {
  }

  // Private constructor for Own.  Do not make public.
  explicit cmValue(std::string&& value)
    : Owned(std::make_shared<std::string const>(std::move(value)))
    , Value(Owned.get())
  {
  }

  // Private constructor for Share.  Do not make public.
  explicit cmValue(std::shared_ptr<std::string const> value) noexcept
    : Owned(std::move(value))
    , Value(Owned.get())
  {
  }

  static std::string const Empty;
  std::shared_ptr<std::string const> Owned;
  std::string const* Value = nullptr;
};

std::ostream& operator<<(std::ostream& o, cmValue v);

inline bool operator==(cmValue l, cmValue r) noexcept
{
  return l.Compare(r) == 0;
}
inline bool operator!=(cmValue l, cmValue r) noexcept
{
  return l.Compare(r) != 0;
}
inline bool operator<(cmValue l, cmValue r) noexcept
{
  return l.Compare(r) < 0;
}
inline bool operator<=(cmValue l, cmValue r) noexcept
{
  return l.Compare(r) <= 0;
}
inline bool operator>(cmValue l, cmValue r) noexcept
{
  return l.Compare(r) > 0;
}
inline bool operator>=(cmValue l, cmValue r) noexcept
{
  return l.Compare(r) >= 0;
}

inline bool operator==(cmValue l, std::string_view r) noexcept
{
  return l.Compare(r) == 0;
}
inline bool operator!=(cmValue l, std::string_view r) noexcept
{
  return l.Compare(r) != 0;
}
inline bool operator<(cmValue l, std::string_view r) noexcept
{
  return l.Compare(r) < 0;
}
inline bool operator<=(cmValue l, std::string_view r) noexcept
{
  return l.Compare(r) <= 0;
}
inline bool operator>(cmValue l, std::string_view r) noexcept
{
  return l.Compare(r) > 0;
}
inline bool operator>=(cmValue l, std::string_view r) noexcept
{
  return l.Compare(r) >= 0;
}

inline bool operator==(cmValue l, std::nullptr_t) noexcept
{
  return l.Compare(cmValue{}) == 0;
}
inline bool operator!=(cmValue l, std::nullptr_t) noexcept
{
  return l.Compare(cmValue{}) != 0;
}
inline bool operator<(cmValue l, std::nullptr_t) noexcept
{
  return l.Compare(cmValue{}) < 0;
}
inline bool operator<=(cmValue l, std::nullptr_t) noexcept
{
  return l.Compare(cmValue{}) <= 0;
}
inline bool operator>(cmValue l, std::nullptr_t) noexcept
{
  return l.Compare(cmValue{}) > 0;
}
inline bool operator>=(cmValue l, std::nullptr_t) noexcept
{
  return l.Compare(cmValue{}) >= 0;
}

/**
 * Does a string indicate a true or ON value? This is not the same as ifdef.
 */
inline bool cmIsOn(std::string_view val)
{
  return cmValue::IsOn(val);
}
inline bool cmIsOn(char const* val)
{
  return cmValue::IsOn(val);
}
inline bool cmIsOn(cmValue val)
{
  return val.IsOn();
}

/**
 * Does a string indicate a false or off value ? Note that this is
 * not the same as !IsOn(...) because there are a number of
 * ambiguous values such as "/usr/local/bin" a path will result in
 * IsON and IsOff both returning false. Note that the special path
 * NOTFOUND, *-NOTFOUND or IGNORE will cause IsOff to return true.
 */
inline bool cmIsOff(std::string_view val)
{
  return cmValue::IsOff(val);
}
inline bool cmIsOff(char const* val)
{
  return cmValue::IsOff(val);
}
inline bool cmIsOff(cmValue val)
{
  return val.IsOff();
}

/** Return true if value is NOTFOUND or ends in -NOTFOUND.  */
inline bool cmIsNOTFOUND(std::string_view val)
{
  return cmValue::IsNOTFOUND(val);
}
inline bool cmIsNOTFOUND(cmValue val)
{
  return val.IsNOTFOUND();
}

/** Check for non-empty Property/Variable value.  */
constexpr bool cmNonempty(std::string_view val)
{
  return !cmValue::IsEmpty(val);
}
constexpr bool cmNonempty(char const* val)
{
  return !cmValue::IsEmpty(val);
}
inline bool cmNonempty(cmValue val)
{
  return !val.IsEmpty();
}

/**
 * Does a string indicates that CMake/CPack/CTest internally
 * forced this value. This is not the same as On, but this
 * may be considered as "internally switched on".
 */
inline bool cmIsInternallyOn(std::string_view val)
{
  return cmValue::IsInternallyOn(val);
}
inline bool cmIsInternallyOn(char const* val)
{
  return cmValue::IsInternallyOn(val);
}
inline bool cmIsInternallyOn(cmValue val)
{
  return val.IsInternallyOn();
}
