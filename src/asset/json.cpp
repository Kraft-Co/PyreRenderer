#include "asset/json.h"

#include <charconv>
#include <cmath>
#include <cstdint>

namespace pyre::json {

namespace {
const Value kNull;
constexpr int kMaxDepth = 128;
constexpr std::size_t kMaxValues = 4'000'000;
} // namespace

long long Value::index(long long fallback) const {
    if (type_ != Type::Number || !(number_ >= 0) || number_ > 9007199254740992.0 || std::floor(number_) != number_)
        return fallback;
    return static_cast<long long>(number_);
}

const Value& Value::operator[](std::size_t i) const { return i < array_.size() ? array_[i] : kNull; }

const Value& Value::operator[](std::string_view key) const {
    for (const auto& m : object_)
        if (m.first == key) return m.second;
    return kNull;
}

class Parser {
public:
    explicit Parser(std::string_view t) : s_(t) {}

    bool run(Value& out, std::string& error) {
        if (s_.substr(0, 3) == "\xEF\xBB\xBF") pos_ = 3;
        bool ok = value(out, 0);
        if (ok) {
            skipSpace();
            if (pos_ != s_.size()) ok = fail("unexpected data after the document");
        }
        if (!ok) error = "JSON error at byte " + std::to_string(pos_) + ": " + error_;
        return ok;
    }

private:
    bool fail(const char* why) {
        if (error_.empty()) error_ = why;
        return false;
    }
    void skipSpace() {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\r' || s_[pos_] == '\n')) ++pos_;
    }
    bool eat(char c) {
        skipSpace();
        if (pos_ < s_.size() && s_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }
    bool literal(std::string_view word) {
        if (s_.substr(pos_, word.size()) != word) return fail("unknown literal");
        pos_ += word.size();
        return true;
    }

    bool value(Value& v, int depth) {
        if (depth > kMaxDepth) return fail("nested too deeply");
        if (++count_ > kMaxValues) return fail("too many values");
        skipSpace();
        if (pos_ >= s_.size()) return fail("unexpected end");
        const char c = s_[pos_];
        if (c == '{') {
            ++pos_;
            v.type_ = Value::Type::Object;
            if (eat('}')) return true;
            do {
                skipSpace();
                std::string key;
                if (pos_ >= s_.size() || s_[pos_] != '"') return fail("expected a key");
                if (!string(key)) return false;
                if (!eat(':')) return fail("expected ':'");
                v.object_.emplace_back(std::move(key), Value{});
                if (!value(v.object_.back().second, depth + 1)) return false;
            } while (eat(','));
            return eat('}') || fail("expected '}'");
        }
        if (c == '[') {
            ++pos_;
            v.type_ = Value::Type::Array;
            if (eat(']')) return true;
            do {
                v.array_.emplace_back();
                if (!value(v.array_.back(), depth + 1)) return false;
            } while (eat(','));
            return eat(']') || fail("expected ']'");
        }
        if (c == '"') {
            v.type_ = Value::Type::String;
            return string(v.string_);
        }
        if (c == 't' || c == 'f') {
            v.type_ = Value::Type::Bool;
            v.number_ = c == 't' ? 1 : 0;
            return literal(c == 't' ? "true" : "false");
        }
        if (c == 'n') return literal("null");
        v.type_ = Value::Type::Number;
        return number(v.number_);
    }

    bool digits() {
        const std::size_t start = pos_;
        while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        return pos_ > start;
    }

    bool number(double& out) {
        const std::size_t start = pos_;
        if (pos_ < s_.size() && s_[pos_] == '-') ++pos_;
        if (pos_ < s_.size() && s_[pos_] == '0') ++pos_;
        else if (!digits()) return fail("expected a value");
        if (pos_ < s_.size() && s_[pos_] == '.') {
            ++pos_;
            if (!digits()) return fail("bad fraction");
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
            if (!digits()) return fail("bad exponent");
        }
        const auto r = std::from_chars(s_.data() + start, s_.data() + pos_, out);
        if (r.ec != std::errc() || !std::isfinite(out)) return fail("number out of range");
        return true;
    }

    bool hex4(std::uint32_t& out) {
        if (s_.size() - pos_ < 4) return fail("bad \\u escape");
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = s_[pos_++];
            out <<= 4;
            if (c >= '0' && c <= '9') out |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') out |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') out |= static_cast<std::uint32_t>(c - 'A' + 10);
            else return fail("bad \\u escape");
        }
        return true;
    }

    static void utf8(std::string& s, std::uint32_t c) {
        if (c < 0x80) {
            s += static_cast<char>(c);
        } else if (c < 0x800) {
            s += static_cast<char>(0xC0 | (c >> 6));
            s += static_cast<char>(0x80 | (c & 63));
        } else if (c < 0x10000) {
            s += static_cast<char>(0xE0 | (c >> 12));
            s += static_cast<char>(0x80 | ((c >> 6) & 63));
            s += static_cast<char>(0x80 | (c & 63));
        } else {
            s += static_cast<char>(0xF0 | (c >> 18));
            s += static_cast<char>(0x80 | ((c >> 12) & 63));
            s += static_cast<char>(0x80 | ((c >> 6) & 63));
            s += static_cast<char>(0x80 | (c & 63));
        }
    }

    bool string(std::string& out) {
        ++pos_; // opening quote
        while (pos_ < s_.size()) {
            const char c = s_[pos_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return fail("control character in string");
            if (c != '\\') {
                out += c;
                continue;
            }
            if (pos_ >= s_.size()) break;
            const char e = s_[pos_++];
            switch (e) {
            case '"': case '\\': case '/': out += e; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                std::uint32_t c1 = 0;
                if (!hex4(c1)) return false;
                if (c1 >= 0xD800 && c1 < 0xDC00) {
                    std::uint32_t c2 = 0;
                    if (s_.substr(pos_, 2) != "\\u") return fail("unpaired surrogate");
                    pos_ += 2;
                    if (!hex4(c2)) return false;
                    if (c2 < 0xDC00 || c2 > 0xDFFF) return fail("unpaired surrogate");
                    c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00);
                } else if (c1 >= 0xDC00 && c1 < 0xE000) {
                    return fail("unpaired surrogate");
                }
                utf8(out, c1);
                break;
            }
            default: return fail("unknown escape");
            }
        }
        return fail("unterminated string");
    }

    std::string_view s_;
    std::size_t pos_ = 0;
    std::size_t count_ = 0;
    std::string error_;
};

bool parse(std::string_view text, Value& out, std::string& error) {
    out = Value{};
    return Parser(text).run(out, error);
}

} // namespace pyre::json
