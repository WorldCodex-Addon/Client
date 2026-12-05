#pragma once

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <variant>

namespace wcx {

class LuaValue;

// A Lua table key: a number or a (byte) string. Numbers sort before strings.
struct LuaKey {
    std::variant<double, std::string> v;

    LuaKey(double n) : v(n) {} // NOLINT(google-explicit-constructor)
    LuaKey(int n) : v(static_cast<double>(n)) {} // NOLINT(google-explicit-constructor)
    LuaKey(long long n) : v(static_cast<double>(n)) {} // NOLINT(google-explicit-constructor)
    LuaKey(std::string s) : v(std::move(s)) {} // NOLINT(google-explicit-constructor)
    LuaKey(const char *s) : v(std::string(s)) {} // NOLINT(google-explicit-constructor)

    bool isNumber() const { return v.index() == 0; }
    double number() const { return std::get<0>(v); }
    const std::string &string() const { return std::get<1>(v); }

    bool operator<(const LuaKey &o) const { return v < o.v; }
    bool operator==(const LuaKey &o) const { return v == o.v; }
};

using LuaTable = std::map<LuaKey, LuaValue>;

// A Lua value as read from a SavedVariables file. Tables are shared (cheap to copy) and never
// hold nil values: setting nil removes the key, as in Lua.
class LuaValue {
public:
    enum class Type { Nil, Boolean, Number, String, Table };

    LuaValue() = default;
    LuaValue(std::nullptr_t) {} // NOLINT(google-explicit-constructor)
    LuaValue(bool b) : m_v(b) {} // NOLINT(google-explicit-constructor)
    LuaValue(double n) : m_v(n) {} // NOLINT(google-explicit-constructor)
    LuaValue(int n) : m_v(static_cast<double>(n)) {} // NOLINT(google-explicit-constructor)
    LuaValue(long long n) : m_v(static_cast<double>(n)) {} // NOLINT(google-explicit-constructor)
    LuaValue(std::string s) : m_v(std::move(s)) {} // NOLINT(google-explicit-constructor)
    LuaValue(const char *s) : m_v(std::string(s)) {} // NOLINT(google-explicit-constructor)

    static LuaValue newTable();

    Type type() const { return static_cast<Type>(m_v.index()); }
    bool isNil() const { return type() == Type::Nil; }
    bool isBool() const { return type() == Type::Boolean; }
    bool isNumber() const { return type() == Type::Number; }
    bool isString() const { return type() == Type::String; }
    bool isTable() const { return type() == Type::Table; }

    bool toBool() const { return isBool() && std::get<bool>(m_v); }
    double toNumber(double fallback = 0) const { return isNumber() ? std::get<double>(m_v) : fallback; }
    const std::string &toString() const;
    const LuaTable &table() const; // empty table when this is no table
    LuaTable &mutableTable(); // turns this value into a table when it is none

    // Python truthiness, as merge.py tests values: nil, false, 0, "" and {} are false.
    bool truthy() const;

    // Field access; a missing key or a non-table gives nil.
    const LuaValue &operator[](const LuaKey &key) const;
    bool has(const LuaKey &key) const { return !(*this)[key].isNil(); }
    void set(const LuaKey &key, LuaValue value);

    // `rec.get(key) or fallback` in merge.py.
    LuaValue orElse(const LuaValue &fallback) const { return truthy() ? *this : fallback; }

    bool operator==(const LuaValue &o) const;

private:
    std::variant<std::monostate, bool, double, std::string, std::shared_ptr<LuaTable>> m_v;
};

// Builds an array-like table {1 = a, 2 = b, ...}. Nil entries keep their index but are left out.
LuaValue luaArray(std::initializer_list<LuaValue> values);

} // namespace wcx
