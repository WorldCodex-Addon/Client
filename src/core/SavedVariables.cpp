#include "SavedVariables.h"

#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>

#include <QByteArrayView>

namespace wcx {

namespace {

constexpr int kMaxDepth = 200;

// Locale independent: the C library's strtod reads "12,5" under a German locale.
bool parseDouble(std::string_view text, double &out) {
    bool ok = false;
    out = QByteArrayView(text.data(), static_cast<qsizetype>(text.size())).toDouble(&ok);
    return ok;
}

bool isNameStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
bool isNameChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

class Parser {
public:
    explicit Parser(std::string_view text) : s(text) {
        // UTF-8 byte order mark
        if (s.size() >= 3 && s.starts_with("\xEF\xBB\xBF"))
            i = 3;
    }

    LuaTable assignments() {
        LuaTable out;
        skipSpace();
        while (i < s.size()) {
            std::string name = parseName();
            skipSpace();
            expect('=');
            LuaValue v = value(0);
            if (!v.isNil())
                out[LuaKey(std::move(name))] = std::move(v);
            skipSpace();
            if (i < s.size() && s[i] == ';') {
                ++i;
                skipSpace();
            }
        }
        return out;
    }

private:
    std::string_view s;
    size_t i = 0;

    [[noreturn]] void fail(const std::string &what) const {
        // line number for the error message
        size_t line = 1;
        for (size_t k = 0; k < i && k < s.size(); ++k)
            if (s[k] == '\n')
                ++line;
        throw LuaParseError(what + " (line " + std::to_string(line) + ")");
    }

    void skipSpace() {
        while (i < s.size()) {
            char c = s[i];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v') {
                ++i;
            } else if (c == '-' && i + 1 < s.size() && s[i + 1] == '-') {
                i += 2;
                if (i + 1 < s.size() && s[i] == '[' && s[i + 1] == '[') {
                    auto end = s.find("]]", i + 2);
                    i = end == std::string_view::npos ? s.size() : end + 2;
                } else {
                    auto end = s.find('\n', i);
                    i = end == std::string_view::npos ? s.size() : end + 1;
                }
            } else {
                break;
            }
        }
    }

    void expect(char c) {
        skipSpace();
        if (i >= s.size() || s[i] != c)
            fail(std::string("expected '") + c + "'");
        ++i;
    }

    std::string parseName() {
        if (i >= s.size() || !isNameStart(s[i]))
            fail("expected a name");
        size_t start = i;
        while (i < s.size() && isNameChar(s[i]))
            ++i;
        return std::string(s.substr(start, i - start));
    }

    LuaValue value(int depth) {
        skipSpace();
        if (i >= s.size())
            fail("unexpected end of file");
        char c = s[i];
        if (c == '"' || c == '\'')
            return {parseString()};
        if (c == '{')
            return parseTable(depth + 1);
        if (c == '-' || c == '.' || std::isdigit(static_cast<unsigned char>(c)))
            return {parseNumber()};
        if (isNameStart(c)) {
            std::string name = parseName();
            if (name == "true")
                return {true};
            if (name == "false")
                return {false};
            if (name == "nil")
                return {};
            if (name == "inf" || name == "nan")
                return {0.0}; // not representable in uploads
            fail("unexpected name '" + name + "'");
        }
        fail(std::string("unexpected character '") + c + "'");
    }

    double parseNumber() {
        size_t start = i;
        bool negative = false;
        if (s[i] == '-') {
            negative = true;
            ++i;
        }
        if (i + 1 < s.size() && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X')) {
            i += 2;
            size_t hs = i;
            while (i < s.size() && std::isxdigit(static_cast<unsigned char>(s[i])))
                ++i;
            if (i == hs)
                fail("bad hex number");
            unsigned long long v = 0;
            std::from_chars(s.data() + hs, s.data() + i, v, 16);
            return negative ? -static_cast<double>(v) : static_cast<double>(v);
        }
        if (i < s.size() && isNameStart(s[i])) { // -inf, -nan
            parseName();
            return 0.0;
        }
        while (i < s.size()) {
            char c = s[i];
            const bool exponentSign = (c == '+' || c == '-') && (s[i - 1] == 'e' || s[i - 1] == 'E');
            if (std::isdigit(static_cast<unsigned char>(c)) || c == '.' || c == 'e' || c == 'E' || exponentSign) {
                ++i;
            } else {
                break;
            }
        }
        std::string num(s.substr(start, i - start));
        double v = 0;
        if (!parseDouble(num, v))
            fail("bad number '" + num + "'");
        return v;
    }

    std::string parseString() {
        char quote = s[i++];
        std::string out;
        while (true) {
            if (i >= s.size())
                fail("unterminated string");
            char c = s[i++];
            if (c == quote)
                return out;
            if (c == '\n')
                fail("line break in string");
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (i >= s.size())
                fail("unterminated string");
            char e = s[i++];
            switch (e) {
            case 'n':
                out.push_back('\n');
                break;
            case 't':
                out.push_back('\t');
                break;
            case 'r':
                out.push_back('\r');
                break;
            case 'a':
                out.push_back('\a');
                break;
            case 'b':
                out.push_back('\b');
                break;
            case 'f':
                out.push_back('\f');
                break;
            case 'v':
                out.push_back('\v');
                break;
            case '\n':
                out.push_back('\n');
                break;
            case '\r':
                out.push_back('\n');
                if (i < s.size() && s[i] == '\n')
                    ++i;
                break;
            case 'x': {
                int v = 0;
                int n = 0;
                while (n < 2 && i < s.size() && std::isxdigit(static_cast<unsigned char>(s[i]))) {
                    char h = s[i++];
                    v = v * 16 + (std::isdigit(static_cast<unsigned char>(h)) ? h - '0' : (std::tolower(h) - 'a' + 10));
                    ++n;
                }
                out.push_back(static_cast<char>(v));
                break;
            }
            case 'z':
                while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i])))
                    ++i;
                break;
            default:
                if (std::isdigit(static_cast<unsigned char>(e))) {
                    int v = e - '0';
                    int n = 1;
                    while (n < 3 && i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
                        v = v * 10 + (s[i++] - '0');
                        ++n;
                    }
                    out.push_back(static_cast<char>(static_cast<unsigned>(v) & 0xFFU));
                } else {
                    out.push_back(e); // \\ \" \' and anything unknown
                }
            }
        }
    }

    LuaValue parseTable(int depth) {
        if (depth > kMaxDepth)
            fail("table nested too deep");
        ++i; // {
        LuaValue t = LuaValue::newTable();
        LuaTable &tab = t.mutableTable();
        long long index = 1;
        while (true) {
            skipSpace();
            if (i >= s.size())
                fail("unterminated table");
            if (s[i] == '}') {
                ++i;
                return t;
            }
            if (s[i] == '[') {
                ++i;
                LuaValue key = value(depth);
                expect(']');
                expect('=');
                LuaValue v = value(depth);
                if (key.isNumber()) {
                    if (!v.isNil())
                        tab[LuaKey(key.toNumber())] = std::move(v);
                } else if (key.isString()) {
                    if (!v.isNil())
                        tab[LuaKey(key.toString())] = std::move(v);
                } else {
                    fail("unsupported table key");
                }
            } else if (isNameStart(s[i])) {
                // `name = value`, or a bare value such as true/false/nil
                size_t save = i;
                std::string name = parseName();
                skipSpace();
                if (i < s.size() && s[i] == '=') {
                    ++i;
                    LuaValue v = value(depth);
                    if (!v.isNil())
                        tab[LuaKey(std::move(name))] = std::move(v);
                } else {
                    i = save;
                    LuaValue v = value(depth);
                    if (!v.isNil())
                        tab[LuaKey(static_cast<double>(index))] = std::move(v);
                    ++index;
                }
            } else {
                LuaValue v = value(depth);
                if (!v.isNil())
                    tab[LuaKey(static_cast<double>(index))] = std::move(v);
                ++index;
            }
            skipSpace();
            if (i < s.size() && (s[i] == ',' || s[i] == ';'))
                ++i;
        }
    }
};

} // namespace

LuaTable parseSavedVariables(std::string_view text) { return Parser(text).assignments(); }

} // namespace wcx
