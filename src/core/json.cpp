#include "core/json.h"

#include <cstdlib>

namespace bt {

const JsonValue* JsonValue::Find(const std::string& key) const {
    if (type != Type::Object) return nullptr;
    for (size_t i = 0; i < keys.size(); ++i) {
        if (keys[i] == key) return &members[i];
    }
    return nullptr;
}

namespace {

constexpr int kMaxDepth = 64;

class JsonParser {
public:
    explicit JsonParser(const std::string& text) : text_(text) {}

    Result<JsonValue> ParseDocument() {
        JsonValue root;
        if (!ParseValue(root, 0)) return Result<JsonValue>::Fail(Err::Config, error_);
        SkipSpace();
        if (pos_ != text_.size()) {
            Fail("unexpected text after the end of the document");
            return Result<JsonValue>::Fail(Err::Config, error_);
        }
        return Result<JsonValue>::Success(std::move(root));
    }

private:
    bool Fail(const std::string& what) {
        int line = 1;
        for (size_t i = 0; i < pos_ && i < text_.size(); ++i) {
            if (text_[i] == '\n') ++line;
        }
        error_ = "JSON line " + std::to_string(line) + ": " + what;
        return false;
    }

    void SkipSpace() {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
            ++pos_;
        }
    }

    bool Consume(const char* word) {
        size_t i = 0;
        while (word[i] != '\0') {
            if (pos_ + i >= text_.size() || text_[pos_ + i] != word[i]) return false;
            ++i;
        }
        pos_ += i;
        return true;
    }

    bool ParseValue(JsonValue& out, int depth) {
        if (depth > kMaxDepth) return Fail("nested too deeply");
        SkipSpace();
        if (pos_ >= text_.size()) return Fail("unexpected end of file");

        const char c = text_[pos_];
        if (c == '{') return ParseObject(out, depth);
        if (c == '[') return ParseArray(out, depth);
        if (c == '"') {
            out.type = JsonValue::Type::String;
            return ParseString(out.stringValue);
        }
        if (Consume("true")) {
            out.type = JsonValue::Type::Bool;
            out.boolValue = true;
            return true;
        }
        if (Consume("false")) {
            out.type = JsonValue::Type::Bool;
            out.boolValue = false;
            return true;
        }
        if (Consume("null")) {
            out.type = JsonValue::Type::Null;
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) return ParseNumber(out);
        return Fail(std::string("unexpected character '") + c + "'");
    }

    bool ParseObject(JsonValue& out, int depth) {
        out.type = JsonValue::Type::Object;
        ++pos_;  // '{'
        SkipSpace();
        if (pos_ < text_.size() && text_[pos_] == '}') {
            ++pos_;
            return true;
        }
        while (true) {
            SkipSpace();
            if (pos_ >= text_.size() || text_[pos_] != '"') return Fail("expected a member name");
            std::string key;
            if (!ParseString(key)) return false;
            SkipSpace();
            if (pos_ >= text_.size() || text_[pos_] != ':') return Fail("expected ':' after \"" + key + "\"");
            ++pos_;
            JsonValue value;
            if (!ParseValue(value, depth + 1)) return false;
            out.keys.push_back(key);
            out.members.push_back(std::move(value));

            SkipSpace();
            if (pos_ >= text_.size()) return Fail("unexpected end of file in an object");
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == '}') {
                ++pos_;
                return true;
            }
            return Fail("expected ',' or '}'");
        }
    }

    bool ParseArray(JsonValue& out, int depth) {
        out.type = JsonValue::Type::Array;
        ++pos_;  // '['
        SkipSpace();
        if (pos_ < text_.size() && text_[pos_] == ']') {
            ++pos_;
            return true;
        }
        while (true) {
            JsonValue value;
            if (!ParseValue(value, depth + 1)) return false;
            out.items.push_back(std::move(value));

            SkipSpace();
            if (pos_ >= text_.size()) return Fail("unexpected end of file in an array");
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == ']') {
                ++pos_;
                return true;
            }
            return Fail("expected ',' or ']'");
        }
    }

    bool ParseNumber(JsonValue& out) {
        const size_t start = pos_;
        if (text_[pos_] == '-') ++pos_;
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            const bool numberChar = (c >= '0' && c <= '9') || c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-';
            if (!numberChar) break;
            ++pos_;
        }
        const std::string token = text_.substr(start, pos_ - start);
        char* end = nullptr;
        const double value = std::strtod(token.c_str(), &end);
        if (end == token.c_str() || *end != '\0') {
            pos_ = start;
            return Fail("bad number '" + token + "'");
        }
        out.type = JsonValue::Type::Number;
        out.numberValue = value;
        return true;
    }

    static void AppendUtf8(std::string& out, unsigned long codePoint) {
        if (codePoint < 0x80) {
            out.push_back(static_cast<char>(codePoint));
        } else if (codePoint < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
            out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
        } else if (codePoint < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
            out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
            out.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
        }
    }

    bool ParseHex4(unsigned long& out) {
        if (pos_ + 4 > text_.size()) return Fail("bad \\u escape");
        const std::string digits = text_.substr(pos_, 4);
        char* end = nullptr;
        out = std::strtoul(digits.c_str(), &end, 16);
        if (*end != '\0') return Fail("bad \\u escape");
        pos_ += 4;
        return true;
    }

    bool ParseString(std::string& out) {
        ++pos_;  // opening quote
        out.clear();
        while (true) {
            if (pos_ >= text_.size()) return Fail("unterminated string");
            const char c = text_[pos_++];
            if (c == '"') return true;
            if (c != '\\') {
                out.push_back(c);  // UTF-8 bytes pass through unchanged
                continue;
            }
            if (pos_ >= text_.size()) return Fail("unterminated string");
            const char e = text_[pos_++];
            switch (e) {
                case '"':
                case '\\':
                case '/':
                    out.push_back(e);
                    break;
                case 'b':
                    out.push_back('\b');
                    break;
                case 'f':
                    out.push_back('\f');
                    break;
                case 'n':
                    out.push_back('\n');
                    break;
                case 'r':
                    out.push_back('\r');
                    break;
                case 't':
                    out.push_back('\t');
                    break;
                case 'u': {
                    unsigned long codePoint = 0;
                    if (!ParseHex4(codePoint)) return false;
                    const bool highSurrogate = codePoint >= 0xD800 && codePoint <= 0xDBFF;
                    if (highSurrogate && Consume("\\u")) {
                        unsigned long low = 0;
                        if (!ParseHex4(low)) return false;
                        codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (low - 0xDC00);
                    }
                    AppendUtf8(out, codePoint);
                    break;
                }
                default:
                    return Fail(std::string("bad escape '\\") + e + "'");
            }
        }
    }

    const std::string& text_;
    size_t pos_ = 0;
    std::string error_;
};

}  // namespace

Result<JsonValue> ParseJson(const std::string& text) {
    JsonParser parser(text);
    return parser.ParseDocument();
}

}  // namespace bt
