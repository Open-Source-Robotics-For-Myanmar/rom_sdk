# $\color{#00c853}{\text{Logger အလုပ်လုပ်ပုံနှင့် အသုံးပြုနည်း}}$

[`include/ct_follower_png/logger.hpp`](../include/ct_follower_png/logger.hpp), [`src/logger.cc`](./logger.cc)

`Logger` သည် ROS logging (`RCLCPP_*`) အပေါ် မမှီခိုဘဲ `rom::tools::cout` မှတစ်ဆင့် log level tag၊ အရောင် (`rom::tools::Color`) နှင့် rate-limiting (`throttle` / `once`) တို့ဖြင့် thread-safe ဖြစ်အောင် ထုတ်ပေးသော component ဖြစ်သည်။

## $\color{red}{\text{အလုပ်လုပ်ပုံ Flow}}$

```mermaid
flowchart TD
    Caller["Caller: log() / logf() / log_throttled() / log_once()"]
    ValidateTag["level_tag(level) စစ်ဆေးခြင်း<br/>[INFO] / [WARN] / [ERROR]"]
    CheckLimited{"once သို့မဟုတ်<br/>throttle_ms > 0 လား?"}
    ValidateKey{"key.component နှင့်<br/>key.event ပါသလား?"}
    ThrowKey["throw std::invalid_argument"]
    Lock["std::lock_guard<std::mutex> lock(mutex_)"]
    GetTime["limited ဖြစ်လျှင် now_() ခေါ်ယူခြင်း"]
    CheckHistory{"history_ ထဲတွင် key ရှိပြီး<br/>once သို့မဟုတ် elapsed < throttle_ms လား?"}
    Skip["Return (Log မထုတ်ဘဲ ကျော်သွားသည်)"]
    Format["format() callback ဖြင့်<br/>std::snprintf message တည်ဆောက်ခြင်း"]
    Sink["sink_(level, message, color)<br/>Default: rom::tools::cout << color << tag << message"]
    UpdateHistory["limited ဖြစ်လျှင် history_[key] = now သိမ်းခြင်း"]
    Done["Return"]

    Caller --> ValidateTag --> CheckLimited
    CheckLimited -- "Yes" --> ValidateKey
    CheckLimited -- "No" --> Lock
    ValidateKey -- "No (Empty)" --> ThrowKey
    ValidateKey -- "Yes" --> Lock
    Lock --> GetTime --> CheckHistory
    CheckHistory -- "Yes (Rate-limited)" --> Skip
    CheckHistory -- "No (Allow)" --> Format
    Format --> Sink --> UpdateHistory --> Done

    classDef entry fill:#1b5e20,stroke:#00c853,color:#ffffff;
    classDef process fill:#0d47a1,stroke:#00e5ff,color:#ffffff;
    classDef decision fill:#e65100,stroke:#ff9100,color:#ffffff;
    classDef error fill:#b71c1c,stroke:#ff5252,color:#ffffff;
    classDef output fill:#4a148c,stroke:#ea80fc,color:#ffffff;

    class Caller entry;
    class ValidateTag,Lock,GetTime,Format,UpdateHistory process;
    class CheckLimited,ValidateKey,CheckHistory decision;
    class ThrowKey,Skip error;
    class Sink,Done output;
```

### $\color{cyan}{\text{အဓိက အစိတ်အပိုင်းများ}}$

| အစိတ်အပိုင်း | တာဝန် |
|---|---|
| `LogLevel` | `Info`, `Warning`, `Error` ဟူ၍ သုံးမျိုးရှိပြီး `[INFO] `, `[WARN] `, `[ERROR] ` tag များ ထုတ်ပေးသည်။ |
| `LogKey` | `{component, event}` pair ဖြင့် rate-limit မှတ်တမ်း (`history_`) ကို ခွဲခြားသိမ်းဆည်းသည်။ |
| `emit()` | Mutex lock ရယူပြီး rate-limit စစ်ဆေးခြင်း၊ ခွင့်ပြုမှသာ string format လုပ်ခြင်းနှင့် `sink_` သို့ ပို့ခြင်းတို့ကို လုပ်ဆောင်သည်။ |
| `logger()` | Process တစ်ခုလုံးအတွက် shared `Logger` singleton reference ကို ပြန်ပေးသည်။ |

## $\color{red}{\text{C++ Code Examples}}$

### $\color{cyan}{\text{၁။ ပုံမှန် အသုံးပြုနည်း Shared Logger}}$

```cpp
#include "ct_follower_png/logger.hpp"

void example_runtime_logging(double target_speed, int lost_frames)
{
    using ct_follower_png::LogKey;
    using ct_follower_png::LogLevel;
    using Color = ct_follower_png::Logger::Color;

    auto &log = ct_follower_png::logger();

    // 1. Plain string log (Default color = Color::White)
    log.log(LogLevel::Info, "Guidance initialized");

    // 2. Formatted log (printf-style) with custom color
    log.logf(LogLevel::Info, Color::BrightGreen,
        "Target reacquired | speed=%.2f m/s", target_speed);

    // 3. Throttled log: တူညီသော LogKey အတွက် 1000 ms ပြည့်မှ တစ်ကြိမ်သာ ထုတ်ပေးသည်
    log.log_throttled(LogLevel::Warning,
        LogKey{"guidance", "track_lost"}, 1000, Color::Yellow,
        "Track lost frames=%d", lost_frames);

    // 4. Log once: တူညီသော LogKey အတွက် logger သက်တမ်းတစ်လျှောက် ပထမဆုံးတစ်ကြိမ်သာ ထုတ်ပေးသည်
    log.log_once(LogLevel::Error,
        LogKey{"follower", "csv_open_failed"}, Color::Red,
        "Failed to open telemetry CSV file");
}
```

### $\color{cyan}{\text{၂။ Custom Sink နှင့် Clock ထည့်သွင်း၍ စမ်းသပ်နည်း Unit Test ပုံစံ}}$

```cpp
#include "ct_follower_png/logger.hpp"

#include <chrono>
#include <vector>

void example_custom_logger_for_test()
{
    using namespace std::chrono_literals;
    using ct_follower_png::Logger;
    using ct_follower_png::LogKey;
    using ct_follower_png::LogLevel;

    Logger::TimePoint fake_now{0ms};
    std::vector<std::string> captured_messages;

    Logger custom_log(
        [&](LogLevel, const std::string &msg, Logger::Color) {
            captured_messages.push_back(msg);
        },
        [&]() { return fake_now; });

    const LogKey key{"guidance", "searching"};

    custom_log.log_throttled(LogLevel::Info, key, 500, "Searching target...");
    fake_now += 200ms;
    custom_log.log_throttled(LogLevel::Info, key, 500, "Searching target..."); // 200ms < 500ms ဖြစ်၍ ကျော်သွားမည်
    fake_now += 400ms;
    custom_log.log_throttled(LogLevel::Info, key, 500, "Searching target..."); // 600ms >= 500ms ဖြစ်၍ ထပ်ထုတ်မည်
}
```

References:
- [`include/ct_follower_png/logger.hpp`](../include/ct_follower_png/logger.hpp)
- [`src/logger.cc`](./logger.cc)
- [`src/vision_png_control.cc`](./vision_png_control.cc)
- [`test/test_logger.cpp`](../test/test_logger.cpp)
