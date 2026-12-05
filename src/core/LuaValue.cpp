#include "LuaValue.h"

namespace wcx {

namespace {
const LuaValue kNil;
const std::string kEmptyString;
const LuaTable kEmptyTable;
} // namespace

LuaValue LuaValue::newTable() {
    LuaValue v;
    v.m_v = std::make_shared<LuaTable>();
    return v;
}

const std::string &LuaValue::toString() const { return isString() ? std::get<std::string>(m_v) : kEmptyString; }

const LuaTable &LuaValue::table() const { return isTable() ? *std::get<std::shared_ptr<LuaTable>>(m_v) : kEmptyTable; }

LuaTable &LuaValue::mutableTable() {
    if (!isTable())
        m_v = std::make_shared<LuaTable>();
    auto &ptr = std::get<std::shared_ptr<LuaTable>>(m_v);
    if (ptr.use_count() > 1) // copy on write: other values share this table
        ptr = std::make_shared<LuaTable>(*ptr);
    return *ptr;
}

bool LuaValue::truthy() const {
    switch (type()) {
    case Type::Nil:
        return false;
    case Type::Boolean:
        return std::get<bool>(m_v);
    case Type::Number:
        return std::get<double>(m_v) != 0;
    case Type::String:
        return !std::get<std::string>(m_v).empty();
    case Type::Table:
        return !std::get<std::shared_ptr<LuaTable>>(m_v)->empty();
    }
    return false;
}

const LuaValue &LuaValue::operator[](const LuaKey &key) const {
    if (!isTable())
        return kNil;
    const auto &t = *std::get<std::shared_ptr<LuaTable>>(m_v);
    auto it = t.find(key);
    return it == t.end() ? kNil : it->second;
}

void LuaValue::set(const LuaKey &key, LuaValue value) {
    auto &t = mutableTable();
    if (value.isNil())
        t.erase(key);
    else
        t[key] = std::move(value);
}

bool LuaValue::operator==(const LuaValue &o) const {
    if (type() != o.type())
        return false;
    if (isTable())
        return table() == o.table();
    return m_v == o.m_v;
}

LuaValue luaArray(std::initializer_list<LuaValue> values) {
    LuaValue t = LuaValue::newTable();
    int i = 1;
    for (const auto &v : values)
        t.set(i++, v);
    return t;
}

} // namespace wcx
