/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2024 - kunitoki@gmail.com

   YUP is an open source library subject to open-source licensing.

   The code included in this file is provided under the terms of the ISC license
   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
   to use, copy, modify, and/or distribute this software for any purpose with or
   without fee is hereby granted provided that the above copyright notice and
   this permission notice appear in all copies.

   YUP IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
   DISCLAIMED.

  ==============================================================================

   This file is part of the JUCE library.
   Copyright (c) 2022 - Raw Material Software Limited

   JUCE is an open source library subject to commercial or open-source
   licensing.

   The code included in this file is provided under the terms of the ISC license
   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
   To use, copy, modify, and/or distribute this software for any purpose with or
   without fee is hereby granted provided that the above copyright notice and
   this permission notice appear in all copies.

   JUCE IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
   DISCLAIMED.

  ==============================================================================
*/

namespace yup
{

namespace TimeHelpers
{
static constexpr int64 floorDivide (int64 value, int divisor) noexcept
{
    return value / divisor - (value % divisor < 0 ? 1 : 0);
}

#if YUP_WINDOWS
static int daysFromJan1 (int year, int month) noexcept;
#endif

static std::tm millisToLocal (int64 millis) noexcept
{
    std::tm result {};
#if YUP_WINDOWS
    const auto seconds = floorDivide (millis, 1000);
    if (seconds >= 0)
    {
        if (_localtime64_s (&result, &seconds) != 0)
            return {};
    }
    else
    {
        // The Windows CRT rejects negative Unix timestamps.
        constexpr int64 epochOffsetSeconds = 11644473600;
        if (seconds < -epochOffsetSeconds)
            return {};

        const auto fileTime = std::bit_cast<FILETIME> ((seconds + epochOffsetSeconds) * 10000000);
        SYSTEMTIME utc {}, local {};
        if (! FileTimeToSystemTime (&fileTime, &utc) || ! SystemTimeToTzSpecificLocalTime (nullptr, &utc, &local))
            return {};

        result.tm_year = local.wYear - 1900;
        result.tm_mon = local.wMonth - 1;
        result.tm_mday = local.wDay;
        result.tm_yday = daysFromJan1 (local.wYear, result.tm_mon) + local.wDay - 1;
        result.tm_wday = local.wDayOfWeek;
        result.tm_hour = local.wHour;
        result.tm_min = local.wMinute;
        result.tm_sec = local.wSecond;
    }
#else
    const auto now = (time_t) floorDivide (millis, 1000);

    if (localtime_r (&now, &result) == nullptr)
        return {};
#endif

    return result;
}

static String formatString (const String& userFormat, const std::tm* const tm)
{
#if YUP_ANDROID
    using StringType = CharPointer_UTF8;
#elif YUP_WINDOWS
    using StringType = CharPointer_UTF16;
#else
    using StringType = CharPointer_UTF32;
#endif

#ifdef YUP_MSVC
    if (tm->tm_year < -1900 || tm->tm_year > 8099)
        return {}; // Visual Studio's library can only handle 0 -> 9999 AD
#endif

    // A literal prefix distinguishes successful empty output from a too-small buffer.
    const auto format = "!" + userFormat;

    for (size_t bufferSize = 256;; bufferSize += 256)
    {
        HeapBlock<StringType::CharType> buffer (bufferSize);

        auto numChars =
#if YUP_ANDROID
            strftime (buffer, bufferSize - 1, format.toUTF8(), tm);
#elif YUP_WINDOWS
            wcsftime (buffer, bufferSize - 1, format.toWideCharPointer(), tm);
#else
            wcsftime (buffer, bufferSize - 1, format.toUTF32(), tm);
#endif

        if (numChars > 0)
            return String (StringType (buffer.getData() + 1));
    }
}

//==============================================================================
static bool isLeapYear (int year) noexcept
{
    return (year % 400 == 0) || ((year % 100 != 0) && (year % 4 == 0));
}

static int daysFromJan1 (int year, int month) noexcept
{
    const short dayOfYear[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 0, 31, 60, 91, 121, 152, 182, 213, 244, 274, 305, 335 };

    return dayOfYear[(isLeapYear (year) ? 12 : 0) + month];
}

static int64 daysFromYear0 (int year) noexcept
{
    const auto previous = int64 (year) - 1;
    return 365 * previous + floorDivide (previous, 400) - floorDivide (previous, 100) + floorDivide (previous, 4);
}

static int64 daysFrom1970 (int year) noexcept
{
    return daysFromYear0 (year) - daysFromYear0 (1970);
}

static int64 daysFrom1970 (int year, int month) noexcept
{
    if (month > 11)
    {
        year += month / 12;
        month %= 12;
    }
    else if (month < 0)
    {
        auto numYears = (11 - month) / 12;
        year -= numYears;
        month += 12 * numYears;
    }

    return daysFrom1970 (year) + daysFromJan1 (year, month);
}

static int64 mktime_local (const std::tm& t) noexcept
{
    auto t1 = t;
    const auto result = mktime (&t1);

    jassert (t.tm_year == t1.tm_year
        && t.tm_mon  == t1.tm_mon
        && t.tm_mday == t1.tm_mday
        && t.tm_hour == t1.tm_hour
        && t.tm_min  == t1.tm_min
        && t.tm_sec  == t1.tm_sec);

    return (int64) result;
}

// There's no posix function that does a UTC version of mktime,
// so annoyingly we need to implement this manually..
static int64 mktime_utc (const std::tm& t) noexcept
{
    return 24 * 3600 * (daysFrom1970 (t.tm_year + 1900, t.tm_mon) + (t.tm_mday - 1))
         + 3600 * t.tm_hour
         + 60 * t.tm_min
         + t.tm_sec;
}

static Atomic<uint32> lastMSCounterValue { (uint32) 0 };

static constexpr int32 millisecondsUntil (uint32 target, uint32 now) noexcept
{
    return (int32) (target - now);
}

static_assert (millisecondsUntil (1, 0xffffffffu) == 2);
static_assert (millisecondsUntil (0xffffffffu, 1) == -2);

static String getUTCOffsetString (int utcOffsetSeconds, bool includeSemiColon)
{
    if (const auto seconds = utcOffsetSeconds)
    {
        const auto minutes = std::abs (seconds / 60);

        return String::formatted (includeSemiColon ? "%c%02d:%02d"
                                                   : "%c%02d%02d",
                                  seconds < 0 ? '-' : '+',
                                  minutes / 60,
                                  minutes % 60);
    }

    return "Z";
}
} // namespace TimeHelpers

//==============================================================================
Time::Time (int64 ms) noexcept
    : millisSinceEpoch (ms)
{
}

Time::Time (int year, int month, int day, int hours, int minutes, int seconds, int milliseconds, bool useLocalTime) noexcept
{
    std::tm t;
    t.tm_year = year - 1900;
    t.tm_mon = month;
    t.tm_mday = day;
    t.tm_hour = hours;
    t.tm_min = minutes;
    t.tm_sec = seconds;
    t.tm_isdst = useLocalTime ? -1 : 0;

    millisSinceEpoch = milliseconds + 1000 * (useLocalTime
        ? TimeHelpers::mktime_local (t)
        : TimeHelpers::mktime_utc (t));
}

//==============================================================================
int64 Time::currentTimeMillis() noexcept
{
#if YUP_WINDOWS
    struct _timeb t;
    _ftime_s (&t);
    return ((int64) t.time) * 1000 + t.millitm;
#else
    struct timeval tv;
    gettimeofday (&tv, nullptr);
    return ((int64) tv.tv_sec) * 1000 + tv.tv_usec / 1000;
#endif
}

Time YUP_CALLTYPE Time::getCurrentTime() noexcept
{
    return Time (currentTimeMillis());
}

//==============================================================================
uint32 yup_millisecondsSinceStartup() noexcept;

uint32 Time::getMillisecondCounter() noexcept
{
    auto now = yup_millisecondsSinceStartup();

    if (now < TimeHelpers::lastMSCounterValue.get())
    {
        // in multi-threaded apps this might be called concurrently, so
        // make sure that our last counter value only increases and doesn't
        // go backwards..
        if (now < TimeHelpers::lastMSCounterValue.get() - (uint32) 1000)
            TimeHelpers::lastMSCounterValue = now;
    }
    else
    {
        TimeHelpers::lastMSCounterValue = now;
    }

    return now;
}

uint32 Time::getApproximateMillisecondCounter() noexcept
{
    auto t = TimeHelpers::lastMSCounterValue.get();
    return t == 0 ? getMillisecondCounter() : t;
}

void Time::waitForMillisecondCounter (uint32 targetTime) noexcept
{
    for (;;)
    {
        const auto toWait = TimeHelpers::millisecondsUntil (targetTime, getMillisecondCounter());
        if (toWait <= 0)
            break;

        if (toWait > 2)
        {
            Thread::sleep (jmin (20, toWait >> 1));
        }
        else
        {
            // xxx should consider using mutex_pause on the mac as it apparently
            // makes it seem less like a spinlock and avoids lowering the thread pri.
            for (int i = 10; --i >= 0;)
                Thread::yield();
        }
    }
}

//==============================================================================
double Time::highResolutionTicksToSeconds (const int64 ticks) noexcept
{
    return (double) ticks / (double) getHighResolutionTicksPerSecond();
}

int64 Time::secondsToHighResolutionTicks (const double seconds) noexcept
{
    return (int64) (seconds * (double) getHighResolutionTicksPerSecond());
}

//==============================================================================
String Time::toString (bool includeDate,
                       bool includeTime,
                       bool includeSeconds,
                       bool use24HourClock) const
{
    String result;

    if (includeDate)
    {
        result << getDayOfMonth() << ' '
               << getMonthName (true) << ' '
               << getYear();

        if (includeTime)
            result << ' ';
    }

    if (includeTime)
    {
        auto mins = getMinutes();

        result << (use24HourClock ? getHours() : getHoursInAmPmFormat())
               << (mins < 10 ? ":0" : ":") << mins;

        if (includeSeconds)
        {
            auto secs = getSeconds();
            result << (secs < 10 ? ":0" : ":") << secs;
        }

        if (! use24HourClock)
            result << (isAfternoon() ? "pm" : "am");
    }

    return result.trimEnd();
}

String Time::formatted (const String& format) const
{
    std::tm t (TimeHelpers::millisToLocal (millisSinceEpoch));
    return TimeHelpers::formatString (format, &t);
}

//==============================================================================
int Time::getYear() const noexcept { return TimeHelpers::millisToLocal (millisSinceEpoch).tm_year + 1900; }

int Time::getMonth() const noexcept { return TimeHelpers::millisToLocal (millisSinceEpoch).tm_mon; }

int Time::getDayOfYear() const noexcept { return TimeHelpers::millisToLocal (millisSinceEpoch).tm_yday; }

int Time::getDayOfMonth() const noexcept { return TimeHelpers::millisToLocal (millisSinceEpoch).tm_mday; }

int Time::getDayOfWeek() const noexcept { return TimeHelpers::millisToLocal (millisSinceEpoch).tm_wday; }

int Time::getHours() const noexcept { return TimeHelpers::millisToLocal (millisSinceEpoch).tm_hour; }

int Time::getMinutes() const noexcept { return TimeHelpers::millisToLocal (millisSinceEpoch).tm_min; }

int Time::getSeconds() const noexcept { return (int) negativeAwareModulo<int64> (TimeHelpers::floorDivide (millisSinceEpoch, 1000), 60); }

int Time::getMilliseconds() const noexcept { return (int) negativeAwareModulo<int64> (millisSinceEpoch, 1000); }

int Time::getHoursInAmPmFormat() const noexcept
{
    auto hours = getHours();

    if (hours == 0)
        return 12;
    if (hours <= 12)
        return hours;

    return hours - 12;
}

bool Time::isAfternoon() const noexcept
{
    return getHours() >= 12;
}

bool Time::isDaylightSavingTime() const noexcept
{
    return TimeHelpers::millisToLocal (millisSinceEpoch).tm_isdst != 0;
}

String Time::getTimeZone() const
{
    String zone[2];

#if YUP_WINDOWS
    _tzset();

    for (int i = 0; i < 2; ++i)
    {
        char name[128] = { 0 };
        size_t length;
        _get_tzname (&length, name, sizeof (name) - 1, i);
        zone[i] = name;
    }
#else
    YUP_BEGIN_IGNORE_DEPRECATION_WARNINGS

    tzset();

    auto zonePtr = (const char**) tzname;
    zone[0] = zonePtr[0];
    zone[1] = zonePtr[1];

    YUP_END_IGNORE_DEPRECATION_WARNINGS
#endif

    if (isDaylightSavingTime())
    {
        zone[0] = zone[1];

        if (zone[0].length() > 3
            && zone[0].containsIgnoreCase ("daylight")
            && zone[0].contains ("GMT"))
            zone[0] = "BST";
    }

    return zone[0].substring (0, 3);
}

int Time::getUTCOffsetSeconds() const noexcept
{
    const auto local = TimeHelpers::millisToLocal (millisSinceEpoch);
    return (int) (TimeHelpers::mktime_utc (local) - TimeHelpers::floorDivide (millisSinceEpoch, 1000));
}

String Time::getUTCOffsetString (bool includeSemiColon) const
{
    return TimeHelpers::getUTCOffsetString (getUTCOffsetSeconds(), includeSemiColon);
}

String Time::toISO8601 (bool includeDividerCharacters) const
{
    return String::formatted (includeDividerCharacters ? "%04d-%02d-%02dT%02d:%02d:%02d.%03d"
                                                       : "%04d%02d%02dT%02d%02d%02d.%03d",
                              getYear(),
                              getMonth() + 1,
                              getDayOfMonth(),
                              getHours(),
                              getMinutes(),
                              getSeconds(), getMilliseconds())
         + getUTCOffsetString (includeDividerCharacters);
}

static int parseFixedSizeInt (String::CharPointerType& t, int numChars) noexcept
{
    int n = 0;

    for (int i = numChars; --i >= 0;)
    {
        auto digit = (int) (*t - '0');

        if (! isPositiveAndBelow (digit, 10))
            return -1;

        ++t;
        n = n * 10 + digit;
    }

    return n;
}

Time Time::fromISO8601 (StringRef iso)
{
    auto t = iso.text;
    const auto consume = [&t] (yup_wchar c)
    {
        if (*t != c)
            return false;

        ++t;
        return true;
    };

    const auto year = parseFixedSizeInt (t, 4);
    if (year < 0)
        return {};

    const auto dateDividers = consume ('-');
    const auto month = parseFixedSizeInt (t, 2);
    if (month < 1 || month > 12 || consume ('-') != dateDividers)
        return {};

    const auto day = parseFixedSizeInt (t, 2);

    const auto daysInMonth = TimeHelpers::daysFrom1970 (year, month) - TimeHelpers::daysFrom1970 (year, month - 1);
    if (day < 1 || day > daysInMonth)
        return {};

    int hours = 0, minutes = 0, milliseconds = 0;

    if (consume ('T'))
    {
        hours = parseFixedSizeInt (t, 2);

        if (hours < 0 || hours > 24)
            return {};

        const auto timeDividers = consume (':');
        minutes = parseFixedSizeInt (t, 2);
        if (minutes < 0 || minutes >= 60 || consume (':') != timeDividers)
            return {};

        const auto seconds = parseFixedSizeInt (t, 2);

        if (seconds < 0 || seconds > 60 || (hours == 24 && (minutes != 0 || seconds != 0)))
            return {};

        if (consume ('.') || consume (','))
        {
            if (*t < '0' || *t > '9')
                return {};

            for (int scale = 100; *t >= '0' && *t <= '9'; scale /= 10)
            {
                const auto digit = (int) t.getAndAdvance() - '0';
                if (hours == 24 && digit != 0)
                    return {};

                milliseconds += digit * scale;
            }
        }

        milliseconds += 1000 * seconds;
    }

    const auto nextChar = *t;

    if (nextChar == '-' || nextChar == '+')
    {
        ++t;
        const auto offsetHours = parseFixedSizeInt (t, 2);

        if (offsetHours < 0 || offsetHours >= 24)
            return {};

        consume (':');
        const auto offsetMinutes = parseFixedSizeInt (t, 2);

        if (offsetMinutes < 0 || offsetMinutes >= 60)
            return {};

        auto offsetMs = (offsetHours * 60 + offsetMinutes) * 60 * 1000;
        milliseconds += nextChar == '-' ? offsetMs : -offsetMs; // NB: this seems backwards but is correct!
    }
    else if (nextChar == 'Z')
        ++t;

    if (! t.isEmpty())
        return {};

    return Time (year, month - 1, day, hours, minutes, 0, milliseconds, false);
}

String Time::getMonthName (const bool threeLetterVersion) const
{
    return getMonthName (getMonth(), threeLetterVersion);
}

String Time::getWeekdayName (const bool threeLetterVersion) const
{
    return getWeekdayName (getDayOfWeek(), threeLetterVersion);
}

static const char* const shortMonthNames[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
static const char* const longMonthNames[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };

String Time::getMonthName (int monthNumber, const bool threeLetterVersion)
{
    monthNumber %= 12;

    return TRANS (threeLetterVersion ? shortMonthNames[monthNumber]
                                     : longMonthNames[monthNumber]);
}

String Time::getWeekdayName (int day, const bool threeLetterVersion)
{
    static const char* const shortDayNames[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    static const char* const longDayNames[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };

    day %= 7;

    return TRANS (threeLetterVersion ? shortDayNames[day]
                                     : longDayNames[day]);
}

//==============================================================================
Time& Time::operator+= (RelativeTime delta) noexcept
{
    millisSinceEpoch += delta.inMilliseconds();
    return *this;
}

Time& Time::operator-= (RelativeTime delta) noexcept
{
    millisSinceEpoch -= delta.inMilliseconds();
    return *this;
}

Time operator+ (Time time, RelativeTime delta) noexcept
{
    Time t (time);
    return t += delta;
}

Time operator- (Time time, RelativeTime delta) noexcept
{
    Time t (time);
    return t -= delta;
}

Time operator+ (RelativeTime delta, Time time) noexcept
{
    Time t (time);
    return t += delta;
}

RelativeTime operator- (Time time1, Time time2) noexcept { return RelativeTime::milliseconds (time1.toMilliseconds() - time2.toMilliseconds()); }

bool operator== (Time time1, Time time2) noexcept { return time1.toMilliseconds() == time2.toMilliseconds(); }

bool operator!= (Time time1, Time time2) noexcept { return time1.toMilliseconds() != time2.toMilliseconds(); }

bool operator< (Time time1, Time time2) noexcept { return time1.toMilliseconds() < time2.toMilliseconds(); }

bool operator> (Time time1, Time time2) noexcept { return time1.toMilliseconds() > time2.toMilliseconds(); }

bool operator<= (Time time1, Time time2) noexcept { return time1.toMilliseconds() <= time2.toMilliseconds(); }

bool operator>= (Time time1, Time time2) noexcept { return time1.toMilliseconds() >= time2.toMilliseconds(); }

static int getMonthNumberForCompileDate (const String& m)
{
    for (int i = 0; i < 12; ++i)
        if (m.equalsIgnoreCase (shortMonthNames[i]))
            return i;

    // If you hit this because your compiler has an unusual __DATE__
    // format, let us know so we can add support for it!
    jassertfalse;
    return 0;
}

extern const char* yup_compilationDate;
extern const char* yup_compilationTime;

Time Time::getCompilationDate()
{
    StringArray dateTokens, timeTokens;

    dateTokens.addTokens (yup_compilationDate, true);
    dateTokens.removeEmptyStrings (true);

    timeTokens.addTokens (yup_compilationTime, ":", StringRef());

    return Time (dateTokens[2].getIntValue(),
                 getMonthNumberForCompileDate (dateTokens[0]),
                 dateTokens[1].getIntValue(),
                 timeTokens[0].getIntValue(),
                 timeTokens[1].getIntValue());
}

} // namespace yup
