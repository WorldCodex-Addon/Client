#pragma once

#include "LuaValue.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace wcx {

struct LuaParseError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Parses a SavedVariables file as WoW writes it: `Name = value` assignments whose values are
// literals and table constructors. Nothing is ever executed. Throws LuaParseError.
LuaTable parseSavedVariables(std::string_view text);

} // namespace wcx
