#pragma once

#include "rom/tools/Color.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace rom::tools
{

enum class LogLevel { Info, Warning, Error };

struct LogKey {
    std::string component;
    std::string event;
};

class Logger
{
public:
    using Color = rom::tools::Color;
    using TimePoint = std::chrono::steady_clock::time_point;
    using Sink = std::function<void(LogLevel, const std::string &, Color)>;
    using Now = std::function<TimePoint()>;

    Logger();
    // Callbacks run under the logger lock and must not re-enter this logger.
    explicit Logger(Sink sink, Now now = std::chrono::steady_clock::now);
    Logger(const Logger &) = delete;
    Logger &operator=(const Logger &) = delete;

    void log(LogLevel level, const std::string &message,
        const LogKey &key = {}, int64_t throttle_ms = 0, bool once = false,
        Color color = Color::White);

    template<typename... Args>
    void logf(LogLevel level, const char *format, Args... args)
    {
        logf(level, Color::White, format, args...);
    }

    template<typename... Args>
    void logf(LogLevel level, Color color, const char *format, Args... args)
    {
        emit(level, {}, 0, false, color, [&] { return format_message(format, args...); });
    }

    template<typename... Args>
    void log_throttled(LogLevel level, const LogKey &key, int64_t milliseconds,
        const char *format, Args... args)
    {
        log_throttled(level, key, milliseconds, Color::White, format, args...);
    }

    template<typename... Args>
    void log_throttled(LogLevel level, const LogKey &key, int64_t milliseconds,
        Color color, const char *format, Args... args)
    {
        emit(level, key, milliseconds, false, color,
            [&] { return format_message(format, args...); });
    }

    template<typename... Args>
    void log_once(LogLevel level, const LogKey &key, const char *format, Args... args)
    {
        log_once(level, key, Color::White, format, args...);
    }

    template<typename... Args>
    void log_once(LogLevel level, const LogKey &key, Color color,
        const char *format, Args... args)
    {
        emit(level, key, 0, true, color, [&] { return format_message(format, args...); });
    }

private:
    static const char *level_tag(LogLevel level);
    static std::string format_message(const char *message);

    template<typename... Args>
    static std::string format_message(const char *format, Args... args)
    {
        if (!format) throw std::invalid_argument("Logger format must not be null");
        const int length = std::snprintf(nullptr, 0, format, args...);
        if (length < 0) throw std::runtime_error("Could not format log message");
        std::vector<char> buffer(static_cast<std::size_t>(length) + 1);
        if (std::snprintf(buffer.data(), buffer.size(), format, args...) != length) {
            throw std::runtime_error("Log message changed while formatting");
        }
        return std::string(buffer.data(), static_cast<std::size_t>(length));
    }

    template<typename Format>
    void emit(LogLevel level, const LogKey &key, int64_t throttle_ms,
        bool once, Color color, Format format)
    {
        level_tag(level);
        const bool limited = once || throttle_ms > 0;
        if (limited && (key.component.empty() || key.event.empty())) {
            throw std::invalid_argument("Limited logs require a component and event key");
        }
        std::lock_guard<std::mutex> lock(mutex_);
        const auto now = limited ? now_() : TimePoint{};
        const auto history_key = std::make_pair(key.component, key.event);
        if (limited) {
            const auto previous = history_.find(history_key);
            if (previous != history_.end() &&
                (once || std::chrono::duration_cast<std::chrono::milliseconds>(
                    now - previous->second).count() < throttle_ms)) {
                return;
            }
        }
        sink_(level, format(), color);
        if (limited) history_[history_key] = now;
    }

    Sink sink_;
    Now now_;
    std::mutex mutex_;
    std::map<std::pair<std::string, std::string>, TimePoint> history_;
};

Logger &logger();

}  // namespace rom::tools
