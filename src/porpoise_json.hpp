/* Porpoise - reading the JSON that RetroAchievements and SteamGridDB answer with.
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Whole answers of a few megabytes at most, read once into a small tree. Anything that isn't JSON, or
 * nests deeper than such an answer would, gives a null value: asking a value for what it doesn't hold is
 * always safe and gives an empty one. */
#pragma once

#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace porpoise::json
{
class Value
{
public:
    enum Type { Null, Bool, Number, String, Array, Object };
    Type type = Null;
    std::string text; /* a string's; a number as written */
    bool yes = false;
    std::vector<Value> items;      /* an array's, or an object's */
    std::vector<std::string> keys; /* an object's: items[i] is keys[i]'s */

    const Value &operator[](const char *key) const
    {
        for (std::size_t i = 0; i < keys.size(); ++i)
            if (keys[i] == key)
                return items[i];
        return none();
    }
    std::string str() const { return type == String || type == Number ? text : std::string(); }
    double num(double otherwise = 0) const
    {
        return type == Number || (type == String && !text.empty()) ? std::strtod(text.c_str(), nullptr) : otherwise;
    }
    long long integer(long long otherwise = 0) const
    {
        const double d = num(double(otherwise));
        return d > -9e15 && d < 9e15 ? (long long)d : otherwise;
    }
    bool truth() const { return type == Bool && yes; }
    static const Value &none()
    {
        static const Value v;
        return v;
    }
};

class Reader
{
public:
    explicit Reader(const std::string &s) : s_(s) {}
    bool read(Value &out)
    {
        if (!value(out, 0))
            return false;
        space();
        return at_ == s_.size();
    }

private:
    const std::string &s_;
    std::size_t at_ = 0;

    void space()
    {
        while (at_ < s_.size() && (s_[at_] == ' ' || s_[at_] == '\n' || s_[at_] == '\r' || s_[at_] == '\t'))
            ++at_;
    }
    bool word(const char *w)
    {
        std::size_t n = 0;
        while (w[n])
            ++n;
        if (s_.compare(at_, n, w) != 0)
            return false;
        at_ += n;
        return true;
    }
    static void utf8(std::string &out, std::uint32_t c)
    {
        if (c < 0x80)
            out += char(c);
        else if (c < 0x800)
        {
            out += char(0xC0 | (c >> 6));
            out += char(0x80 | (c & 0x3F));
        }
        else if (c < 0x10000)
        {
            out += char(0xE0 | (c >> 12));
            out += char(0x80 | ((c >> 6) & 0x3F));
            out += char(0x80 | (c & 0x3F));
        }
        else
        {
            out += char(0xF0 | (c >> 18));
            out += char(0x80 | ((c >> 12) & 0x3F));
            out += char(0x80 | ((c >> 6) & 0x3F));
            out += char(0x80 | (c & 0x3F));
        }
    }
    bool hex4(std::uint32_t &out)
    {
        if (at_ + 4 > s_.size())
            return false;
        out = 0;
        for (int i = 0; i < 4; ++i)
        {
            const char c = s_[at_++];
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0)
                return false;
            out = out << 4 | std::uint32_t(d);
        }
        return true;
    }
    bool string(std::string &out)
    {
        ++at_; /* the quote */
        while (at_ < s_.size())
        {
            const char c = s_[at_++];
            if (c == '"')
                return true;
            if (c != '\\')
            {
                out += c;
                continue;
            }
            if (at_ >= s_.size())
                return false;
            const char e = s_[at_++];
            switch (e)
            {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b':
            case 'f': break;
            case 'u':
            {
                std::uint32_t a = 0, b = 0;
                if (!hex4(a))
                    return false;
                if (a >= 0xD800 && a < 0xDC00)
                {
                    /* two halves of one character */
                    if (s_.compare(at_, 2, "\\u") != 0)
                        return false;
                    at_ += 2;
                    if (!hex4(b) || b < 0xDC00 || b > 0xDFFF)
                        return false;
                    a = 0x10000 + ((a - 0xD800) << 10) + (b - 0xDC00);
                }
                else if (a >= 0xDC00 && a <= 0xDFFF)
                    return false;
                if (a)
                    utf8(out, a);
                break;
            }
            default: out += e;
            }
        }
        return false;
    }
    bool value(Value &v, int depth)
    {
        space();
        if (at_ >= s_.size() || depth > 24)
            return false;
        const char c = s_[at_];
        if (c == '"')
        {
            v.type = Value::String;
            return string(v.text);
        }
        if (c == '{' || c == '[')
        {
            const bool object = c == '{';
            const char end = object ? '}' : ']';
            v.type = object ? Value::Object : Value::Array;
            ++at_;
            space();
            if (at_ < s_.size() && s_[at_] == end)
            {
                ++at_;
                return true;
            }
            for (;;)
            {
                std::string key;
                if (object)
                {
                    space();
                    if (at_ >= s_.size() || s_[at_] != '"' || !string(key))
                        return false;
                    space();
                    if (at_ >= s_.size() || s_[at_++] != ':')
                        return false;
                    v.keys.push_back(std::move(key));
                }
                v.items.emplace_back();
                if (!value(v.items.back(), depth + 1))
                    return false;
                space();
                if (at_ >= s_.size())
                    return false;
                const char next = s_[at_++];
                if (next == end)
                    return true;
                if (next != ',')
                    return false;
            }
        }
        if (c == 't' || c == 'f')
        {
            v.type = Value::Bool;
            v.yes = c == 't';
            return word(v.yes ? "true" : "false");
        }
        if (c == 'n')
            return word("null");
        const std::size_t from = at_;
        while (at_ < s_.size() && ((s_[at_] >= '0' && s_[at_] <= '9') || s_[at_] == '-' || s_[at_] == '+' || s_[at_] == '.' ||
                                   s_[at_] == 'e' || s_[at_] == 'E'))
            ++at_;
        v.type = Value::Number;
        v.text = s_.substr(from, at_ - from);
        return at_ > from;
    }
};

/* Null when it isn't JSON. */
inline Value parse(const std::string &s)
{
    Value v;
    if (!Reader(s).read(v))
        return Value{};
    return v;
}
} // namespace porpoise::json
