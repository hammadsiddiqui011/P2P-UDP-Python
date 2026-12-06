#include "Json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace p2p {

// ---------------- construction ----------------

Json::Json() : type_(Type::Null) {}
Json::Json(std::nullptr_t) : type_(Type::Null) {}
Json::Json(bool value) : type_(Type::Bool), bool_(value) {}
Json::Json(int value) : type_(Type::Integer), integer_(value) {}
Json::Json(int64_t value) : type_(Type::Integer), integer_(value) {}
Json::Json(uint32_t value) : type_(Type::Integer), integer_(value) {}
Json::Json(uint64_t value) : type_(Type::Integer), integer_(static_cast<int64_t>(value)) {}
Json::Json(double value) : type_(Type::Real), real_(value) {}
Json::Json(const char* value) : type_(Type::String), string_(value) {}
Json::Json(const std::string& value) : type_(Type::String), string_(value) {}
Json::Json(std::string&& value) : type_(Type::String), string_(std::move(value)) {}

Json Json::array() {
    Json value;
    value.type_ = Type::Array;
    return value;
}

Json Json::object() {
    Json value;
    value.type_ = Type::Object;
    return value;
}

// ---------------- typed access ----------------

bool Json::asBool() const {
    if (type_ != Type::Bool) throw JsonError("not a boolean");
    return bool_;
}

int64_t Json::asInt() const {
    if (type_ != Type::Integer) throw JsonError("not an integer");
    return integer_;
}

double Json::asDouble() const {
    if (type_ == Type::Integer) return static_cast<double>(integer_);
    if (type_ != Type::Real) throw JsonError("not a number");
    return real_;
}

const std::string& Json::asString() const {
    if (type_ != Type::String) throw JsonError("not a string");
    return string_;
}

const Json::Array& Json::asArray() const {
    if (type_ != Type::Array) throw JsonError("not an array");
    return array_;
}

Json::Array& Json::asArray() {
    if (type_ != Type::Array) throw JsonError("not an array");
    return array_;
}

const Json::Object& Json::asObject() const {
    if (type_ != Type::Object) throw JsonError("not an object");
    return object_;
}

// ---------------- arrays ----------------

void Json::push(const Json& value) {
    if (type_ == Type::Null) type_ = Type::Array;
    asArray().push_back(value);
}

size_t Json::size() const {
    if (type_ == Type::Array) return array_.size();
    if (type_ == Type::Object) return object_.size();
    if (type_ == Type::String) return string_.size();
    throw JsonError("value has no size");
}

const Json& Json::operator[](size_t index) const {
    const Array& items = asArray();
    if (index >= items.size()) throw JsonError("index out of range");
    return items[index];
}

Json& Json::operator[](size_t index) {
    Array& items = asArray();
    if (index >= items.size()) throw JsonError("index out of range");
    return items[index];
}

// ---------------- objects ----------------

const Json* Json::find(const std::string& key) const {
    if (type_ != Type::Object) return nullptr;
    for (const Member& member : object_) {
        if (member.first == key) return &member.second;
    }
    return nullptr;
}

bool Json::has(const std::string& key) const {
    return find(key) != nullptr;
}

const Json& Json::at(const std::string& key) const {
    if (type_ != Type::Object) throw JsonError("not an object");
    const Json* value = find(key);
    if (value == nullptr) throw JsonError("missing key: " + key);
    return *value;
}

Json& Json::operator[](const std::string& key) {
    if (type_ == Type::Null) type_ = Type::Object;
    if (type_ != Type::Object) throw JsonError("not an object");
    for (Member& member : object_) {
        if (member.first == key) return member.second;
    }
    object_.emplace_back(key, Json());
    return object_.back().second;
}

Json Json::get(const std::string& key) const {
    const Json* value = find(key);
    return value ? *value : Json();
}

bool Json::operator==(const Json& other) const {
    if (isNumber() && other.isNumber()) {
        if (type_ == Type::Integer && other.type_ == Type::Integer) return integer_ == other.integer_;
        return asDouble() == other.asDouble();
    }
    if (type_ != other.type_) return false;
    switch (type_) {
        case Type::Null: return true;
        case Type::Bool: return bool_ == other.bool_;
        case Type::String: return string_ == other.string_;
        case Type::Array: return array_ == other.array_;
        case Type::Object: return object_ == other.object_;
        default: return false;
    }
}

// ---------------- writing ----------------

namespace {

void appendHex4(std::string& out, unsigned value) {
    char buffer[8];
    std::snprintf(buffer, sizeof(buffer), "\\u%04x", value & 0xFFFF);
    out += buffer;
}

// Reads one UTF-8 character starting at text[i]; moves i past it.
// Invalid bytes are returned as they are (one byte = one character).
unsigned decodeUtf8(const std::string& text, size_t& i) {
    unsigned char first = static_cast<unsigned char>(text[i]);
    int extra = 0;
    unsigned code = first;

    if (first >= 0xF0 && first < 0xF8) { extra = 3; code = first & 0x07; }
    else if (first >= 0xE0) { extra = 2; code = first & 0x0F; }
    else if (first >= 0xC0) { extra = 1; code = first & 0x1F; }

    if (i + extra >= text.size() + (extra ? 0 : 1)) {
        ++i;
        return first;
    }

    for (int k = 1; k <= extra; ++k) {
        unsigned char next = static_cast<unsigned char>(text[i + k]);
        if ((next & 0xC0) != 0x80) {
            ++i;
            return first;
        }
        code = (code << 6) | (next & 0x3F);
    }

    i += extra + 1;
    return code;
}

// Same escaping as Python's json.dumps (ensure_ascii=True)
void appendString(std::string& out, const std::string& text) {
    out += '"';
    size_t i = 0;
    while (i < text.size()) {
        unsigned char c = static_cast<unsigned char>(text[i]);

        if (c < 0x80) {
            ++i;
            switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                case '\b': out += "\\b"; break;
                case '\f': out += "\\f"; break;
                default:
                    if (c < 0x20) appendHex4(out, c);
                    else out += static_cast<char>(c);
            }
            continue;
        }

        unsigned code = decodeUtf8(text, i);
        if (code >= 0x10000) {
            code -= 0x10000;
            appendHex4(out, 0xD800 + (code >> 10));
            appendHex4(out, 0xDC00 + (code & 0x3FF));
        } else {
            appendHex4(out, code);
        }
    }
    out += '"';
}

void appendNewline(std::string& out, int indent, int depth) {
    out += '\n';
    out.append(static_cast<size_t>(indent * depth), ' ');
}

}  // namespace

void Json::dumpTo(std::string& out, int indent, int depth) const {
    switch (type_) {
        case Type::Null:
            out += "null";
            break;

        case Type::Bool:
            out += bool_ ? "true" : "false";
            break;

        case Type::Integer:
            out += std::to_string(integer_);
            break;

        case Type::Real: {
            char buffer[32];
            std::snprintf(buffer, sizeof(buffer), "%.17g", real_);
            std::string text = buffer;
            if (text.find_first_of(".eEn") == std::string::npos) text += ".0";
            out += text;
            break;
        }

        case Type::String:
            appendString(out, string_);
            break;

        case Type::Array:
            if (array_.empty()) {
                out += "[]";
                break;
            }
            out += '[';
            for (size_t i = 0; i < array_.size(); ++i) {
                if (i > 0) out += indent < 0 ? ", " : ",";
                if (indent >= 0) appendNewline(out, indent, depth + 1);
                array_[i].dumpTo(out, indent, depth + 1);
            }
            if (indent >= 0) appendNewline(out, indent, depth);
            out += ']';
            break;

        case Type::Object:
            if (object_.empty()) {
                out += "{}";
                break;
            }
            out += '{';
            for (size_t i = 0; i < object_.size(); ++i) {
                if (i > 0) out += indent < 0 ? ", " : ",";
                if (indent >= 0) appendNewline(out, indent, depth + 1);
                appendString(out, object_[i].first);
                out += ": ";
                object_[i].second.dumpTo(out, indent, depth + 1);
            }
            if (indent >= 0) appendNewline(out, indent, depth);
            out += '}';
            break;
    }
}

std::string Json::dump(int indent) const {
    std::string out;
    dumpTo(out, indent, 0);
    return out;
}

// ---------------- reading ----------------

namespace {

class Parser {
public:
    explicit Parser(const std::string& text) : text_(text) {}

    Json parseDocument() {
        Json value = parseValue();
        skipSpace();
        if (pos_ != text_.size()) fail("extra text after JSON value");
        return value;
    }

private:
    [[noreturn]] void fail(const std::string& message) {
        throw JsonError(message + " at position " + std::to_string(pos_));
    }

    void skipSpace() {
        while (pos_ < text_.size() &&
               (text_[pos_] == ' ' || text_[pos_] == '\t' || text_[pos_] == '\n' || text_[pos_] == '\r')) {
            ++pos_;
        }
    }

    bool match(const char* word) {
        size_t length = std::char_traits<char>::length(word);
        if (text_.compare(pos_, length, word) == 0) {
            pos_ += length;
            return true;
        }
        return false;
    }

    Json parseValue() {
        skipSpace();
        if (pos_ >= text_.size()) fail("unexpected end");

        char c = text_[pos_];
        if (c == '{') return parseObject();
        if (c == '[') return parseArray();
        if (c == '"') return Json(parseString());
        if (match("true")) return Json(true);
        if (match("false")) return Json(false);
        if (match("null")) return Json();
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber();
        fail("unexpected character");
    }

    Json parseObject() {
        Json result = Json::object();
        ++pos_;  // {
        skipSpace();
        if (pos_ < text_.size() && text_[pos_] == '}') {
            ++pos_;
            return result;
        }
        while (true) {
            skipSpace();
            if (pos_ >= text_.size() || text_[pos_] != '"') fail("expected key");
            std::string key = parseString();
            skipSpace();
            if (pos_ >= text_.size() || text_[pos_] != ':') fail("expected ':'");
            ++pos_;
            result[key] = parseValue();
            skipSpace();
            if (pos_ < text_.size() && text_[pos_] == ',') { ++pos_; continue; }
            if (pos_ < text_.size() && text_[pos_] == '}') { ++pos_; return result; }
            fail("expected ',' or '}'");
        }
    }

    Json parseArray() {
        Json result = Json::array();
        ++pos_;  // [
        skipSpace();
        if (pos_ < text_.size() && text_[pos_] == ']') {
            ++pos_;
            return result;
        }
        while (true) {
            result.push(parseValue());
            skipSpace();
            if (pos_ < text_.size() && text_[pos_] == ',') { ++pos_; continue; }
            if (pos_ < text_.size() && text_[pos_] == ']') { ++pos_; return result; }
            fail("expected ',' or ']'");
        }
    }

    unsigned parseHex4() {
        if (pos_ + 4 > text_.size()) fail("short \\u escape");
        unsigned value = 0;
        for (int k = 0; k < 4; ++k) {
            char h = text_[pos_++];
            value <<= 4;
            if (h >= '0' && h <= '9') value |= h - '0';
            else if (h >= 'a' && h <= 'f') value |= h - 'a' + 10;
            else if (h >= 'A' && h <= 'F') value |= h - 'A' + 10;
            else fail("bad \\u escape");
        }
        return value;
    }

    static void appendUtf8(std::string& out, unsigned code) {
        if (code < 0x80) {
            out += static_cast<char>(code);
        } else if (code < 0x800) {
            out += static_cast<char>(0xC0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else if (code < 0x10000) {
            out += static_cast<char>(0xE0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (code >> 18));
            out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
    }

    std::string parseString() {
        ++pos_;  // opening quote
        std::string out;
        while (true) {
            if (pos_ >= text_.size()) fail("unterminated string");
            char c = text_[pos_++];
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20) fail("control character in string");
            if (c != '\\') {
                out += c;
                continue;
            }
            if (pos_ >= text_.size()) fail("unterminated escape");
            char e = text_[pos_++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    unsigned code = parseHex4();
                    // A surrogate pair stands for one character above U+FFFF
                    if (code >= 0xD800 && code <= 0xDBFF && pos_ + 6 <= text_.size() &&
                        text_[pos_] == '\\' && text_[pos_ + 1] == 'u') {
                        size_t saved = pos_;
                        pos_ += 2;
                        unsigned low = parseHex4();
                        if (low >= 0xDC00 && low <= 0xDFFF) {
                            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                        } else {
                            pos_ = saved;
                        }
                    }
                    appendUtf8(out, code);
                    break;
                }
                default:
                    fail("bad escape");
            }
        }
    }

    Json parseNumber() {
        size_t start = pos_;
        bool real = false;
        if (text_[pos_] == '-') ++pos_;
        while (pos_ < text_.size()) {
            char c = text_[pos_];
            if (c >= '0' && c <= '9') { ++pos_; continue; }
            if (c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-') { real = true; ++pos_; continue; }
            break;
        }
        std::string number = text_.substr(start, pos_ - start);
        if (number == "-" || number.empty()) fail("bad number");

        char* end = nullptr;
        if (real) {
            double value = std::strtod(number.c_str(), &end);
            if (*end != '\0') fail("bad number");
            return Json(value);
        }
        long long value = std::strtoll(number.c_str(), &end, 10);
        if (*end != '\0') fail("bad number");
        return Json(static_cast<int64_t>(value));
    }

    const std::string& text_;
    size_t pos_ = 0;
};

}  // namespace

Json Json::parse(const std::string& text) {
    return Parser(text).parseDocument();
}

}  // namespace p2p
