#include "rom/tools/logger/logger.hpp"

#include "rom/tools/CoutTag.h"

namespace rom::tools
{

Logger::Logger()
    : Logger([](LogLevel level, const std::string &message, Color color) {
        rom::tools::cout << color << level_tag(level) << message;
    })
{
}

Logger::Logger(Sink sink, Now now) : sink_(std::move(sink)), now_(std::move(now))
{
    if (!sink_ || !now_) {
        throw std::invalid_argument("Logger requires an output sink and clock");
    }
}

const char *Logger::level_tag(LogLevel level)
{
    switch (level) {
    case LogLevel::Info: return "[INFO] ";
    case LogLevel::Warning: return "[WARN] ";
    case LogLevel::Error: return "[ERROR] ";
    }
    throw std::invalid_argument("Unsupported log level");
}

std::string Logger::format_message(const char *message)
{
    if (!message) throw std::invalid_argument("Logger message must not be null");
    return message;
}

void Logger::log(LogLevel level, const std::string &message,
    const LogKey &key, int64_t throttle_ms, bool once, Color color)
{
    emit(level, key, throttle_ms, once, color, [&]() -> const std::string & {
        return message;
    });
}

Logger &logger()
{
    static Logger instance;
    return instance;
}

}  // namespace 
