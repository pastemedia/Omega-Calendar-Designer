#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace omega::core {

// Minimal zero-dependency JSON value for canonical document serialization and manifests.
class JsonValue {
public:
    using Object = std::map<std::string, JsonValue>;
    using Array = std::vector<JsonValue>;
    using Storage = std::variant<std::nullptr_t, bool, int64_t, double, std::string, Array, Object>;

    JsonValue() : value_(nullptr) {}
    JsonValue(std::nullptr_t) : value_(nullptr) {}
    JsonValue(bool b) : value_(b) {}
    JsonValue(int i) : value_(static_cast<int64_t>(i)) {}
    JsonValue(int64_t i) : value_(i) {}
    JsonValue(double d) : value_(d) {}
    JsonValue(const char* s) : value_(std::string(s)) {}
    JsonValue(std::string s) : value_(std::move(s)) {}
    JsonValue(Array a) : value_(std::move(a)) {}
    JsonValue(Object o) : value_(std::move(o)) {}

    bool isNull() const { return std::holds_alternative<std::nullptr_t>(value_); }
    bool isBool() const { return std::holds_alternative<bool>(value_); }
    bool isInt() const { return std::holds_alternative<int64_t>(value_); }
    bool isDouble() const { return std::holds_alternative<double>(value_); }
    bool isNumber() const { return isInt() || isDouble(); }
    bool isString() const { return std::holds_alternative<std::string>(value_); }
    bool isArray() const { return std::holds_alternative<Array>(value_); }
    bool isObject() const { return std::holds_alternative<Object>(value_); }

    bool asBool(bool fallback = false) const {
        return isBool() ? std::get<bool>(value_) : fallback;
    }
    int64_t asInt(int64_t fallback = 0) const {
        if (isInt()) return std::get<int64_t>(value_);
        if (isDouble()) return static_cast<int64_t>(std::get<double>(value_));
        return fallback;
    }
    double asDouble(double fallback = 0.0) const {
        if (isDouble()) return std::get<double>(value_);
        if (isInt()) return static_cast<double>(std::get<int64_t>(value_));
        return fallback;
    }
    const std::string& asString() const { return std::get<std::string>(value_); }
    std::string asStringOr(std::string_view fallback = "") const {
        return isString() ? std::get<std::string>(value_) : std::string(fallback);
    }
    const Array& asArray() const { return std::get<Array>(value_); }
    Array& asArray() { return std::get<Array>(value_); }
    const Object& asObject() const { return std::get<Object>(value_); }
    Object& asObject() { return std::get<Object>(value_); }

    bool contains(const std::string& key) const {
        if (!isObject()) return false;
        const auto& obj = std::get<Object>(value_);
        return obj.find(key) != obj.end();
    }

    const JsonValue& at(const std::string& key) const {
        return std::get<Object>(value_).at(key);
    }

    JsonValue& operator[](const std::string& key) {
        if (!isObject()) value_ = Object{};
        return std::get<Object>(value_)[key];
    }

    std::string dump(bool pretty = true, int indent = 0) const;

private:
    Storage value_;
};

struct JsonParseResult {
    std::optional<JsonValue> value;
    std::string error;
    size_t offset = 0;

    bool ok() const { return value.has_value(); }
};

JsonParseResult parseJson(std::string_view input);

} // namespace omega::core
