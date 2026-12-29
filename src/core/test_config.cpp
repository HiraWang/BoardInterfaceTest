#include "core/test_config.h"

#include <cmath>
#include <fstream>
#include <sstream>

#include "core/hex.h"
#include "core/crc32.h"
#include "core/json.h"

namespace bt {

const char* ToString(ComponentKind kind) {
    switch (kind) {
        case ComponentKind::AdcPower:
            return "ADC_PWR";
        case ComponentKind::ManualGpio:
            return "MANUAL_GPIO";
        case ComponentKind::ManualPca:
            return "MANUAL_PCA";
        case ComponentKind::ManualMcpOut:
            return "MANUAL_MCP_OUT";
        case ComponentKind::McpReadGpb:
            return "MCP_READ_GPB";
        case ComponentKind::Mprls:
            return "MPRLS";
        case ComponentKind::Sht41:
            return "SHT41";
        case ComponentKind::Npi:
            return "NPI";
        case ComponentKind::Tca9548Init:
            return "TCA9548_INIT";
        case ComponentKind::Ads1015Channel:
            return "ADS1015_CH";
    }
    return "?";
}

namespace {

const ComponentKind kAllKinds[] = {ComponentKind::AdcPower,      ComponentKind::ManualGpio, ComponentKind::ManualPca,
                                   ComponentKind::ManualMcpOut,  ComponentKind::McpReadGpb, ComponentKind::Mprls,
                                   ComponentKind::Sht41,         ComponentKind::Npi,        ComponentKind::Tca9548Init,
                                   ComponentKind::Ads1015Channel};

const char* const kPowerKeys[] = {"v24", "v12", "v5", "v3v3", "orin_v"};

Status ConfigError(const std::string& path, const std::string& what) {
    return Status::Fail(Err::Config, path + ": " + what);
}

const JsonValue* Member(const JsonValue& object, const char* key) { return object.Find(key); }

Status GetString(const JsonValue& object, const std::string& path, const char* key, bool required, std::string& out) {
    const JsonValue* value = Member(object, key);
    if (value == nullptr) {
        if (required) return ConfigError(path, std::string("missing \"") + key + "\"");
        return Status::Success();
    }
    if (value->type != JsonValue::Type::String)
        return ConfigError(path, std::string("\"") + key + "\" must be a string");
    out = value->stringValue;
    return Status::Success();
}

Status GetNumber(const JsonValue& object, const std::string& path, const char* key, double& out) {
    const JsonValue* value = Member(object, key);
    if (value == nullptr) return ConfigError(path, std::string("missing \"") + key + "\"");
    if (value->type != JsonValue::Type::Number)
        return ConfigError(path, std::string("\"") + key + "\" must be a number");
    out = value->numberValue;
    return Status::Success();
}

// Integer given as a JSON number or as a string ("0x40", "16").
Status GetInt(const JsonValue& object, const std::string& path, const char* key, long low, long high, int& out) {
    const JsonValue* value = Member(object, key);
    if (value == nullptr) return ConfigError(path, std::string("missing \"") + key + "\"");

    long number = 0;
    if (value->type == JsonValue::Type::Number) {
        if (value->numberValue != std::floor(value->numberValue)) {
            return ConfigError(path, std::string("\"") + key + "\" must be an integer");
        }
        number = static_cast<long>(value->numberValue);
    } else if (value->type == JsonValue::Type::String) {
        uint32_t parsed = 0;
        if (!ParseUint(value->stringValue, parsed)) {
            return ConfigError(path, std::string("\"") + key + "\" is not a number: \"" + value->stringValue + "\"");
        }
        number = static_cast<long>(parsed);
    } else {
        return ConfigError(path, std::string("\"") + key + "\" must be a number or a numeric string");
    }

    if (number < low || number > high) {
        return ConfigError(path, std::string("\"") + key + "\" = " + std::to_string(number) + " is outside " +
                                     std::to_string(low) + ".." + std::to_string(high));
    }
    out = static_cast<int>(number);
    return Status::Success();
}

Status GetByte(const JsonValue& object, const std::string& path, const char* key, long low, long high, uint8_t& out) {
    int number = 0;
    Status s = GetInt(object, path, key, low, high, number);
    if (s.Ok()) out = static_cast<uint8_t>(number);
    return s;
}

Status GetEnabled(const JsonValue& object, const std::string& path, bool& out) {
    const JsonValue* value = Member(object, "enabled");
    if (value == nullptr) {
        out = true;
        return Status::Success();
    }
    if (value->type != JsonValue::Type::Bool) return ConfigError(path, "\"enabled\" must be true or false");
    out = value->boolValue;
    return Status::Success();
}

Status GetLimits(const JsonValue& object, const std::string& path, const char* minKey, const char* maxKey, double& min,
                 double& max) {
    Status s = GetNumber(object, path, minKey, min);
    if (!s.Ok()) return s;
    s = GetNumber(object, path, maxKey, max);
    if (!s.Ok()) return s;
    if (min > max) return ConfigError(path, std::string("\"") + minKey + "\" is greater than \"" + maxKey + "\"");
    return Status::Success();
}

Status GetArray(const JsonValue& object, const std::string& path, const char* key, const JsonValue*& out) {
    out = Member(object, key);
    if (out == nullptr) return ConfigError(path, std::string("missing \"") + key + "\"");
    if (!out->IsArray()) return ConfigError(path, std::string("\"") + key + "\" must be an array");
    return Status::Success();
}

Status ParseKind(const std::string& text, const std::string& path, ComponentKind& out) {
    for (ComponentKind kind : kAllKinds) {
        if (text == ToString(kind)) {
            out = kind;
            return Status::Success();
        }
    }
    return ConfigError(path, "unknown kind \"" + text + "\"");
}

// The command of these kinds has no MUX fields, so the chip must sit directly on the bus.
bool NeedsDirectChip(ComponentKind kind) {
    return kind == ComponentKind::ManualPca || kind == ComponentKind::ManualMcpOut ||
           kind == ComponentKind::McpReadGpb || kind == ComponentKind::Tca9548Init;
}

Status ParseComponent(const JsonValue& json, const std::string& path, const Device& device, Component& c) {
    if (!json.IsObject()) return ConfigError(path, "must be an object");
    Status s = GetString(json, path, "name", true, c.name);
    if (!s.Ok()) return s;
    std::string kindText;
    s = GetString(json, path, "kind", true, kindText);
    if (!s.Ok()) return s;
    s = ParseKind(kindText, path, c.kind);
    if (!s.Ok()) return s;

    if (NeedsDirectChip(c.kind) && device.muxAddr != 0) {
        return ConfigError(path, kindText + " has no MUX fields in the protocol, the device's mux_addr must be 0x00");
    }

    switch (c.kind) {
        case ComponentKind::AdcPower: {
            s = GetString(json, path, "key", true, c.key);
            if (!s.Ok()) return s;
            bool known = false;
            for (const char* key : kPowerKeys) {
                if (c.key == key) known = true;
            }
            if (!known) return ConfigError(path, "unknown key \"" + c.key + "\" (v24, v12, v5, v3v3, orin_v)");
            s = GetString(json, path, "unit", false, c.unit);
            if (!s.Ok()) return s;
            return GetLimits(json, path, "min", "max", c.min, c.max);
        }
        case ComponentKind::ManualGpio:
            s = GetInt(json, path, "bit", 0, 15, c.bit);
            if (!s.Ok()) return s;
            return GetString(json, path, "prompt", true, c.prompt);
        case ComponentKind::ManualPca:
            s = GetInt(json, path, "ch", 0, 15, c.channel);
            if (!s.Ok()) return s;
            s = GetInt(json, path, "duty", 0, 100, c.duty);
            if (!s.Ok()) return s;
            return GetString(json, path, "prompt", true, c.prompt);
        case ComponentKind::ManualMcpOut:
            s = GetInt(json, path, "bit", 0, 7, c.bit);
            if (!s.Ok()) return s;
            return GetString(json, path, "prompt", true, c.prompt);
        case ComponentKind::McpReadGpb:
        case ComponentKind::Tca9548Init:
            return Status::Success();
        case ComponentKind::Mprls:
            return GetLimits(json, path, "min", "max", c.min, c.max);
        case ComponentKind::Sht41:
            s = GetLimits(json, path, "t_min", "t_max", c.min, c.max);
            if (!s.Ok()) return s;
            return GetLimits(json, path, "rh_min", "rh_max", c.rhMin, c.rhMax);
        case ComponentKind::Npi:
            return GetLimits(json, path, "raw_min", "raw_max", c.min, c.max);
        case ComponentKind::Ads1015Channel:
            s = GetInt(json, path, "ch", 0, 3, c.channel);
            if (!s.Ok()) return s;
            return GetLimits(json, path, "min_mv", "max_mv", c.min, c.max);
    }
    return Status::Success();
}

Status ParseDevice(const JsonValue& json, const std::string& path, Device& d) {
    if (!json.IsObject()) return ConfigError(path, "must be an object");
    Status s = GetString(json, path, "role", true, d.role);
    if (!s.Ok()) return s;
    s = GetString(json, path, "ic", false, d.ic);
    if (!s.Ok()) return s;
    s = GetByte(json, path, "bus_id", 0, 255, d.busId);
    if (!s.Ok()) return s;
    s = GetByte(json, path, "addr", 0x00, 0x7F, d.addr);
    if (!s.Ok()) return s;
    s = GetByte(json, path, "mux_addr", 0x00, 0x7F, d.muxAddr);
    if (!s.Ok()) return s;
    s = GetByte(json, path, "mux_ch", 0, 7, d.muxCh);
    if (!s.Ok()) return s;
    s = GetEnabled(json, path, d.enabled);
    if (!s.Ok()) return s;

    const JsonValue* components = nullptr;
    s = GetArray(json, path, "components", components);
    if (!s.Ok()) return s;
    for (size_t i = 0; i < components->items.size(); ++i) {
        Component c;
        s = ParseComponent(components->items[i], path + ".components[" + std::to_string(i) + "]", d, c);
        if (!s.Ok()) return s;
        d.components.push_back(c);
    }
    return Status::Success();
}

Status ParseBoard(const JsonValue& json, const std::string& path, Board& b) {
    if (!json.IsObject()) return ConfigError(path, "must be an object");
    Status s = GetString(json, path, "board", true, b.name);
    if (!s.Ok()) return s;
    s = GetString(json, path, "bus_type", false, b.busType);
    if (!s.Ok()) return s;
    s = GetString(json, path, "bus", false, b.bus);
    if (!s.Ok()) return s;
    s = GetEnabled(json, path, b.enabled);
    if (!s.Ok()) return s;

    const JsonValue* devices = nullptr;
    s = GetArray(json, path, "devices", devices);
    if (!s.Ok()) return s;
    for (size_t i = 0; i < devices->items.size(); ++i) {
        Device d;
        s = ParseDevice(devices->items[i], path + ".devices[" + std::to_string(i) + "]", d);
        if (!s.Ok()) return s;
        b.devices.push_back(d);
    }
    return Status::Success();
}

Status ParseUart(const JsonValue& json, const std::string& path, UartMaster& u) {
    if (!json.IsObject()) return ConfigError(path, "must be an object");
    Status s = GetString(json, path, "port", true, u.port);
    if (!s.Ok()) return s;
    int baud = 0;
    s = GetInt(json, path, "baudrate", 1, 0x7FFFFFFF, baud);
    if (!s.Ok()) return s;
    u.baud = static_cast<uint32_t>(baud);
    s = GetByte(json, path, "mod_id", 0, 255, u.modId);
    if (!s.Ok()) return s;
    return GetByte(json, path, "mcu_id", 0, 255, u.mcuId);
}

}  // namespace

Result<TestConfig> ParseTestConfig(const std::string& jsonText) {
    Result<JsonValue> parsed = ParseJson(jsonText);
    if (!parsed.Ok()) return Result<TestConfig>::Fail(parsed.status);
    const JsonValue& root = parsed.value;
    if (!root.IsObject()) return Result<TestConfig>::Fail(ConfigError("(root)", "must be an object"));

    TestConfig config;
    config.textCrc32 = Crc32(jsonText);
    Status s = GetString(root, "(root)", "profile_name", false, config.profileName);
    if (s.Ok()) s = GetString(root, "(root)", "schema_version", false, config.schemaVersion);
    if (!s.Ok()) return Result<TestConfig>::Fail(s);

    const JsonValue* uart = Member(root, "uart_master");
    if (uart == nullptr) return Result<TestConfig>::Fail(ConfigError("(root)", "missing \"uart_master\""));
    s = ParseUart(*uart, "uart_master", config.uart);
    if (!s.Ok()) return Result<TestConfig>::Fail(s);

    const JsonValue* boards = nullptr;
    s = GetArray(root, "(root)", "boards", boards);
    if (!s.Ok()) return Result<TestConfig>::Fail(s);
    for (size_t i = 0; i < boards->items.size(); ++i) {
        Board b;
        s = ParseBoard(boards->items[i], "boards[" + std::to_string(i) + "]", b);
        if (!s.Ok()) return Result<TestConfig>::Fail(s);
        config.boards.push_back(b);
    }
    return Result<TestConfig>::Success(config);
}

Result<TestConfig> LoadTestConfig(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return Result<TestConfig>::Fail(Err::Config, "cannot open " + path);
    std::ostringstream content;
    content << file.rdbuf();
    std::string text = content.str();
    if (text.starts_with("\xEF\xBB\xBF")) text.erase(0, 3);  // UTF-8 BOM

    Result<TestConfig> config = ParseTestConfig(text);
    if (!config.Ok()) config.status.message = path + ": " + config.status.message;
    return config;
}

}  // namespace bt
