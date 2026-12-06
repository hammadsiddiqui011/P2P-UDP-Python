// Small JSON value class: enough for our protocol payloads and manifest files.
//
// Payloads on the wire are JSON objects (see PROTOCOL.md). Objects keep the
// order in which keys were added, like a Python dict, so the packets we build
// look the same as the ones built by the Python version.

#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace p2p {

// Thrown when text is not valid JSON, or a value has the wrong type.
class JsonError : public std::runtime_error {
public:
    explicit JsonError(const std::string& message) : std::runtime_error(message) {}
};

class Json {
public:
    enum class Type { Null, Bool, Integer, Real, String, Array, Object };

    using Array = std::vector<Json>;
    using Member = std::pair<std::string, Json>;
    using Object = std::vector<Member>;

    Json();                          // null
    Json(std::nullptr_t);
    Json(bool value);
    Json(int value);
    Json(int64_t value);
    Json(uint32_t value);
    Json(uint64_t value);
    Json(double value);
    Json(const char* value);
    Json(const std::string& value);
    Json(std::string&& value);

    static Json array();
    static Json object();

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isInteger() const { return type_ == Type::Integer; }
    bool isNumber() const { return type_ == Type::Integer || type_ == Type::Real; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    // Typed access: throws JsonError if the value has another type
    bool asBool() const;
    int64_t asInt() const;
    double asDouble() const;
    const std::string& asString() const;
    const Array& asArray() const;
    Array& asArray();
    const Object& asObject() const;

    // Arrays
    void push(const Json& value);
    size_t size() const;
    const Json& operator[](size_t index) const;
    Json& operator[](size_t index);

    // Objects
    bool has(const std::string& key) const;
    const Json& at(const std::string& key) const;     // throws if missing
    Json& operator[](const std::string& key);         // adds the key if missing
    const Json* find(const std::string& key) const;   // nullptr if missing
    Json get(const std::string& key) const;           // null if missing (like dict.get)

    bool operator==(const Json& other) const;
    bool operator!=(const Json& other) const { return !(*this == other); }

    // Text form. indent < 0: one line with ", " and ": " (same as Python json.dumps).
    // indent >= 0: pretty printed (same as json.dump(..., indent=N)).
    std::string dump(int indent = -1) const;

    static Json parse(const std::string& text);

private:
    void dumpTo(std::string& out, int indent, int depth) const;

    Type type_;
    bool bool_ = false;
    int64_t integer_ = 0;
    double real_ = 0.0;
    std::string string_;
    Array array_;
    Object object_;
};

}  // namespace p2p
