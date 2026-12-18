#include "local_time.h"
#include <cstdlib>
#include <ctime>

namespace local_time {

namespace {
// Reads a POSIX TZ string from left to right. Each take* returns false if what
// comes next is something else.
class Reader {
public:
    explicit Reader(const std::string& text) : next_(text.c_str()) {}

    bool atEnd() const { return *next_ == '\0'; }

    bool take(char c) {
        if (*next_ != c) return false;
        ++next_;
        return true;
    }

    // "CET", or "<+03>" for a name that isn't all letters.
    bool takeName() {
        const bool quoted = take('<');
        int length = 0;
        while (isLetter(*next_) || (quoted && (isDigit(*next_) || *next_ == '+' || *next_ == '-'))) {
            ++next_;
            ++length;
        }
        return length >= 3 && length <= 10 && (!quoted || take('>'));
    }

    bool takeNumber(int from, int to) {
        if (!isDigit(*next_)) return false;
        int number = 0;
        for (int digits = 0; digits < 2 && isDigit(*next_); ++digits) number = number * 10 + (*next_++ - '0');
        return number >= from && number <= to;
    }

    // "3", "5:30" or "2:00:00"
    bool takeTime() {
        return takeNumber(0, 24) && (!take(':') || (takeNumber(0, 59) && (!take(':') || takeNumber(0, 59))));
    }

    bool takeOffset() {
        if (!take('-')) take('+');
        return takeTime();
    }

    // "M3.5.0/3": the last Sunday of March at 3:00
    bool takeDate() {
        return take('M') && takeNumber(1, 12) && take('.') && takeNumber(1, 5) &&
               take('.') && takeNumber(0, 6) && (!take('/') || takeTime());
    }

private:
    static bool isLetter(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
    static bool isDigit(char c) { return c >= '0' && c <= '9'; }

    const char* next_;
};
}  // namespace

bool isUsable(const std::string& timezone) {
    Reader reader(timezone);
    if (!reader.takeName() || !reader.takeOffset()) return false;
    if (reader.atEnd()) return true;  // no summer time
    if (!reader.takeName()) return false;
    if (!reader.take(',')) {
        if (!reader.takeOffset() || !reader.take(',')) return false;
    }
    return reader.takeDate() && reader.take(',') && reader.takeDate() && reader.atEnd();
}

schedule::Seconds toLocal(std::int64_t utc, const std::string& timezone) {
    setenv("TZ", timezone.c_str(), 1);
    tzset();
    const std::time_t clock = static_cast<std::time_t>(utc);
    std::tm local{};
    localtime_r(&clock, &local);
    // Days since 1970; every fourth year is a leap year until 2100.
    const schedule::Seconds days =
        (local.tm_year - 70) * 365 + (local.tm_year - 69) / 4 + local.tm_yday;
    return days * 86400 + local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec;
}

}  // namespace local_time
