#include "core/json.hpp"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <sstream>

namespace omega::core {
namespace {

void escapeString(std::ostringstream& oss, const std::string& s) {
    oss << '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': oss << "\\\""; break;
            case '\\': oss << "\\\\"; break;
            case '\b': oss << "\\b"; break;
            case '\f': oss << "\\f"; break;
            case '\n': oss << "\\n"; break;
            case '\r': oss << "\\r"; break;
            case '\t': oss << "\\t"; break;
            default:
                if (c < 0x20) {
                    oss << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                        << static_cast<unsigned>(c) << std::dec;
                } else {
                    oss << static_cast<char>(c);
                }
                break;
        }
    }
    oss << '"';
}

void writeIndent(std::ostringstream& oss, int level) {
    for (int i = 0; i < level; ++i) oss << "  ";
}

class Parser {
public:
    explicit Parser(std::string_view s) : s_(s) {}

    JsonParseResult parse() {
        skipWs();
        auto val = parseValue(0);
        if (!error_.empty()) return {std::nullopt, error_, pos_};
        skipWs();
        if (pos_ != s_.size()) {
            return {std::nullopt, "Unexpected trailing characters", pos_};
        }
        return {std::move(val), "", pos_};
    }

private:
    static constexpr int kMaxDepth = 128;

    void skipWs() {
        while (pos_ < s_.size()) {
            char c = s_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos_;
            else break;
        }
    }

    JsonValue parseValue(int depth) {
        if (depth > kMaxDepth) {
            error_ = "Maximum JSON nesting depth exceeded";
            return {};
        }
        skipWs();
        if (pos_ >= s_.size()) {
            error_ = "Unexpected end of JSON input";
            return {};
        }
        char c = s_[pos_];
        if (c == 'n') return parseLiteral("null", JsonValue(nullptr));
        if (c == 't') return parseLiteral("true", JsonValue(true));
        if (c == 'f') return parseLiteral("false", JsonValue(false));
        if (c == '"') return parseString();
        if (c == '[') return parseArray(depth + 1);
        if (c == '{') return parseObject(depth + 1);
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) return parseNumber();
        error_ = std::string("Unexpected character: ") + c;
        return {};
    }

    JsonValue parseLiteral(std::string_view lit, JsonValue val) {
        if (s_.substr(pos_, lit.size()) != lit) {
            error_ = std::string("Expected literal ") + std::string(lit);
            return {};
        }
        pos_ += lit.size();
        return val;
    }

    void appendUtf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7Fu) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FFu) {
            out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0xFFFFu) {
            out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0x10FFFFu) {
            out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
    }

    bool parseHex4(uint32_t& out) {
        if (pos_ + 4 > s_.size()) return false;
        out = 0;
        for (int i = 0; i < 4; ++i) {
            char c = s_[pos_++];
            out <<= 4;
            if (c >= '0' && c <= '9') out |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') out |= static_cast<uint32_t>(10 + c - 'a');
            else if (c >= 'A' && c <= 'F') out |= static_cast<uint32_t>(10 + c - 'A');
            else return false;
        }
        return true;
    }

    std::string parseRawString() {
        if (pos_ >= s_.size() || s_[pos_] != '"') {
            error_ = "Expected '\"'";
            return {};
        }
        ++pos_;
        std::string out;
        while (pos_ < s_.size()) {
            char c = s_[pos_++];
            if (c == '"') return out;
            if (c == '\\') {
                if (pos_ >= s_.size()) {
                    error_ = "Unterminated escape sequence";
                    return {};
                }
                char esc = s_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t cp = 0;
                        if (!parseHex4(cp)) {
                            error_ = "Invalid unicode escape";
                            return {};
                        }
                        if (cp >= 0xD800u && cp <= 0xDBFFu &&
                            pos_ + 2 <= s_.size() && s_[pos_] == '\\' && s_[pos_ + 1] == 'u') {
                            pos_ += 2;
                            uint32_t low = 0;
                            if (!parseHex4(low) || low < 0xDC00u || low > 0xDFFFu) {
                                error_ = "Invalid surrogate pair";
                                return {};
                            }
                            cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default:
                        error_ = "Invalid escape character";
                        return {};
                }
            } else {
                out.push_back(c);
            }
        }
        error_ = "Unterminated string";
        return {};
    }

    JsonValue parseString() {
        return JsonValue(parseRawString());
    }

    JsonValue parseArray(int depth) {
        ++pos_; // skip '['
        JsonValue::Array arr;
        skipWs();
        if (pos_ < s_.size() && s_[pos_] == ']') {
            ++pos_;
            return JsonValue(std::move(arr));
        }
        while (true) {
            auto elem = parseValue(depth);
            if (!error_.empty()) return {};
            arr.push_back(std::move(elem));
            skipWs();
            if (pos_ >= s_.size()) {
                error_ = "Unterminated array";
                return {};
            }
            if (s_[pos_] == ']') {
                ++pos_;
                return JsonValue(std::move(arr));
            }
            if (s_[pos_] != ',') {
                error_ = "Expected ',' or ']' in array";
                return {};
            }
            ++pos_;
        }
    }

    JsonValue parseObject(int depth) {
        ++pos_; // skip '{'
        JsonValue::Object obj;
        skipWs();
        if (pos_ < s_.size() && s_[pos_] == '}') {
            ++pos_;
            return JsonValue(std::move(obj));
        }
        while (true) {
            skipWs();
            std::string key = parseRawString();
            if (!error_.empty()) return {};
            skipWs();
            if (pos_ >= s_.size() || s_[pos_] != ':') {
                error_ = "Expected ':' after object key";
                return {};
            }
            ++pos_;
            auto val = parseValue(depth);
            if (!error_.empty()) return {};
            obj[std::move(key)] = std::move(val);
            skipWs();
            if (pos_ >= s_.size()) {
                error_ = "Unterminated object";
                return {};
            }
            if (s_[pos_] == '}') {
                ++pos_;
                return JsonValue(std::move(obj));
            }
            if (s_[pos_] != ',') {
                error_ = "Expected ',' or '}' in object";
                return {};
            }
            ++pos_;
        }
    }

    JsonValue parseNumber() {
        size_t start = pos_;
        bool isFloat = false;
        if (s_[pos_] == '-') ++pos_;
        while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        if (pos_ < s_.size() && s_[pos_] == '.') {
            isFloat = true;
            ++pos_;
            while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            isFloat = true;
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
            while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        }
        std::string numStr(s_.substr(start, pos_ - start));
        if (isFloat) {
            char* end = nullptr;
            double v = std::strtod(numStr.c_str(), &end);
            if (end != numStr.c_str() + numStr.size() || !std::isfinite(v)) {
                error_ = "Invalid floating-point number";
                return {};
            }
            return JsonValue(v);
        }
        char* end = nullptr;
        long long v = std::strtoll(numStr.c_str(), &end, 10);
        if (end != numStr.c_str() + numStr.size()) {
            error_ = "Invalid integer number";
            return {};
        }
        return JsonValue(static_cast<int64_t>(v));
    }

    std::string_view s_;
    size_t pos_ = 0;
    std::string error_;
};

} // namespace

std::string JsonValue::dump(bool pretty, int indent) const {
    std::ostringstream oss;
    if (isNull()) {
        oss << "null";
    } else if (isBool()) {
        oss << (std::get<bool>(value_) ? "true" : "false");
    } else if (isInt()) {
        oss << std::get<int64_t>(value_);
    } else if (isDouble()) {
        double d = std::get<double>(value_);
        if (!std::isfinite(d)) oss << "null";
        else oss << std::setprecision(12) << d;
    } else if (isString()) {
        escapeString(oss, std::get<std::string>(value_));
    } else if (isArray()) {
        const auto& arr = std::get<Array>(value_);
        if (arr.empty()) return "[]";
        oss << '[';
        if (pretty) oss << '\n';
        for (size_t i = 0; i < arr.size(); ++i) {
            if (pretty) writeIndent(oss, indent + 1);
            oss << arr[i].dump(pretty, indent + 1);
            if (i + 1 < arr.size()) oss << ',';
            if (pretty) oss << '\n';
        }
        if (pretty) writeIndent(oss, indent);
        oss << ']';
    } else if (isObject()) {
        const auto& obj = std::get<Object>(value_);
        if (obj.empty()) return "{}";
        oss << '{';
        if (pretty) oss << '\n';
        size_t i = 0;
        for (const auto& [k, v] : obj) {
            if (pretty) writeIndent(oss, indent + 1);
            escapeString(oss, k);
            oss << (pretty ? ": " : ":");
            oss << v.dump(pretty, indent + 1);
            if (++i < obj.size()) oss << ',';
            if (pretty) oss << '\n';
        }
        if (pretty) writeIndent(oss, indent);
        oss << '}';
    }
    return oss.str();
}

JsonParseResult parseJson(std::string_view input) {
    Parser p(input);
    return p.parse();
}

} // namespace omega::core
