#pragma once

// Minimal JSON reader for the test configuration file (no writer, no external dependency).

#include <string>
#include <vector>

#include "core/status.h"

namespace bt {

class JsonValue {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolValue = false;
    double numberValue = 0.0;
    std::string stringValue;         // UTF-8
    std::vector<JsonValue> items;    // Array elements
    std::vector<std::string> keys;   // Object member names, in file order
    std::vector<JsonValue> members;  // Object member values, same order as `keys`

    bool IsObject() const { return type == Type::Object; }
    bool IsArray() const { return type == Type::Array; }

    // Object member, or nullptr when absent (or when this is not an object).
    const JsonValue* Find(const std::string& key) const;
};

// Errors carry the line number of the problem.
Result<JsonValue> ParseJson(const std::string& text);

}  // namespace bt
