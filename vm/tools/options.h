// Command-line options, read strictly: an unknown option, one without its value and one with a value that makes no
// sense each print the reason and the usage text and exit with status 2.
#pragma once
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

#include <strings.h>

namespace within {

class Options {
public:
    Options(const char* program, const char* usage, int argc, char** argv)
        : program_(program), usage_(usage), argc_(argc), argv_(argv) {}

    bool next() { return ++at_ < argc_; }
    const char* arg() const { return argv_[at_]; }
    bool isOption() const { return looksLikeOption(argv_[at_]); }

    bool flag(const char* name) const { return !strcasecmp(argv_[at_], name); }
    // True when the current argument is the option `name`; its value is then what text(), whole() and so on read.
    bool value(const char* name) {
        if (!flag(name)) return false;
        if (!hasValue()) fail(std::string(name) + " needs a value");
        name_ = name;
        value_ = argv_[++at_];
        return true;
    }

    // Whether a value follows the current argument.
    bool hasValue() const { return at_ + 1 < argc_ && !looksLikeOption(argv_[at_ + 1]); }

    // The same for an option that takes a whole number or nothing: text() is empty for nothing.
    bool numberOrNone(const char* name) {
        if (!flag(name)) return false;
        name_ = name;
        value_ = "";
        if (at_ + 1 < argc_ && *argv_[at_ + 1] && !argv_[at_ + 1][std::strspn(argv_[at_ + 1], "0123456789")])
            value_ = argv_[++at_];
        return true;
    }

    // The current argument, which is no option, is then what whole() reads.
    void positional(const char* what) {
        name_ = what;
        value_ = argv_[at_];
    }

    const char* name() const { return name_; }
    const char* text() const { return value_; }
    // The value of -profile, the file to write.
    std::string profileFile() const {
        const std::string v = value_;
        const bool port = v.find_first_not_of("0123456789") == std::string::npos || !strcasecmp(v.c_str(), "any");
        const bool world = v.size() >= 4 && !strcasecmp(v.c_str() + v.size() - 4, ".dmb");
        if (port || world)
            fail(std::string(name_) + " takes the word after it as the file to write, and " + v + " looks like a " +
                 (port ? "port" : "world") + "; give a file, or put the option last to go without a profile");
        return std::filesystem::absolute(v).string();
    }
    long long whole(long long lo, long long hi) const {
        char* end = nullptr;
        errno = 0;
        long long v = std::strtoll(value_, &end, 10);
        if (end == value_ || *end || errno || v < lo || v > hi)
            fail(std::string(name_) + " " + value_ + ": expected a whole number from " + std::to_string(lo) + " to " +
                 std::to_string(hi));
        return v;
    }
    double number() const {
        char* end = nullptr;
        double v = std::strtod(value_, &end);
        if (end == value_ || *end || !std::isfinite(v) || v < 0)
            fail(std::string(name_) + " " + value_ + ": expected a number");
        return v;
    }
    // "30s", "1m30s", "500ms", "2h"; "0" is zero. In seconds.
    double duration() const {
        const char* s = value_;
        double total = 0;
        if (!std::strcmp(s, "0")) return 0;
        do {
            char* end = nullptr;
            double v = (*s >= '0' && *s <= '9') || *s == '.' ? std::strtod(s, &end) : 0;
            double unit = 0;
            if (end && end != s) {
                s = end;
                if (!std::strncmp(s, "ms", 2)) {
                    unit = 0.001;
                    s++;
                } else {
                    unit = *s == 's' ? 1 : *s == 'm' ? 60 : *s == 'h' ? 3600 : 0;
                }
            }
            if (unit == 0) fail(std::string(name_) + " " + value_ + ": expected a duration such as 30s or 1m30s");
            s++;
            total += v * unit;
        } while (*s);
        return total;
    }

    [[noreturn]] void fail(const std::string& why) const {
        std::fprintf(stderr, "%s: %s\n%s", program_, why.c_str(), usage_);
        std::exit(2);
    }
    [[noreturn]] void unknown() const {
        fail(std::string(isOption() ? "unknown option " : "unexpected argument ") + argv_[at_]);
    }

private:
    static bool looksLikeOption(const char* s) {
        return s[0] == '-' && (s[1] == '-' || (s[1] >= 'a' && s[1] <= 'z') || (s[1] >= 'A' && s[1] <= 'Z'));
    }
    const char* program_;
    const char* usage_;
    int argc_;
    char** argv_;
    int at_ = 0;
    const char* name_ = "";
    const char* value_ = "";
};

}  // namespace within
