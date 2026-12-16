#pragma once
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pyre::json {

/// A parsed JSON value. Lookups on the wrong type return a shared null value,
/// so chains such as doc["a"]["b"][3].number(0) are always safe.
class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    bool boolean(bool fallback = false) const { return type_ == Type::Bool ? number_ != 0 : fallback; }
    double number(double fallback = 0) const { return type_ == Type::Number ? number_ : fallback; }
    float real(float fallback = 0) const { return static_cast<float>(number(static_cast<double>(fallback))); }
    /// A non-negative integer up to 2^53, or `fallback`.
    long long index(long long fallback = -1) const;
    const std::string& string() const { return string_; }

    std::size_t size() const { return array_.size(); }
    const Value& operator[](std::size_t i) const;
    const Value& operator[](std::string_view key) const;
    const std::vector<Value>& items() const { return array_; }
    const std::vector<std::pair<std::string, Value>>& members() const { return object_; }

private:
    friend class Parser;
    Type type_ = Type::Null;
    double number_ = 0;
    std::string string_;
    std::vector<Value> array_;
    std::vector<std::pair<std::string, Value>> object_;
};

/// Strict RFC 8259 parser with limits on nesting depth and value count.
bool parse(std::string_view text, Value& out, std::string& error);

} // namespace pyre::json
