# $\color{#00c853}{\text{CsvWriter အလုပ်လုပ်ပုံနှင့် အသုံးပြုနည်း}}$

[`include/ct_follower_png/csv_writer.hpp`](../include/ct_follower_png/csv_writer.hpp), [`src/csv_writer.cc`](./csv_writer.cc)

`CsvWriter` သည် real-time control loop များအတွင်း disk I/O ကြောင့် ကြန့်ကြာမှု (blocking) မဖြစ်စေရန် CSV row string များကို memory queue ထဲသို့ ခဏသိမ်းပြီး သီးခြား background thread (`writer_thread_main`) မှတစ်ဆင့် ဖိုင်ထဲသို့ ရေးပေးသော ROS-independent utility ဖြစ်သည်။

## $\color{red}{\text{အလုပ်လုပ်ပုံ Flow}}$

```mermaid
flowchart TD
    subgraph CALLER["Caller Thread (Control / Main Thread)"]
        Open["ensure_open(path, header)<br/>1. ဖိုင်ကို တစ်ကြိမ်သာ ဖွင့်သည်<br/>2. header ရေးပြီး flush လုပ်သည်<br/>3. writer_thread_main() စတင်သည်"]
        Enqueue["enqueue_row(row)<br/>mutex lock -> queue_.push_back(row)<br/>idle_ = false -> cv_.notify_one()"]
        WaitIdle["wait_idle()<br/>idle_ == true ဖြစ်သည်အထိ<br/>idle_cv_ ဖြင့် စောင့်သည်"]
        Close["close(summary) / ~CsvWriter()<br/>pending_summary_ = summary<br/>stop_requested_ = true<br/>cv_.notify_one() -> thread_.join()"]
    end

    SharedQueue[("Shared State (mutex_)<br/>queue_ (std::deque)<br/>stop_requested_, idle_<br/>pending_summary_")]

    subgraph WORKER["Background Writer Thread (writer_thread_main)"]
        WaitWork["cv_.wait()<br/>!queue_.empty() သို့မဟုတ် stop_requested_ စောင့်သည်"]
        SwapBatch["batch.swap(queue_)<br/>queue_ လွတ်ပြီး stop_requested_ ဖြစ်လျှင် stop = true<br/>(Mutex unlock လုပ်သည်)"]
        WriteBatch["batch ထဲရှိ row အားလုံးကို file_ သို့ ရေးပြီး<br/>file_.flush() လုပ်သည် (Lock မကိုင်ထားပါ)"]
        CheckStop{"stop == true လား?"}
        NotifyIdle["queue_ လွတ်နေလျှင် idle_ = true<br/>idle_cv_.notify_all()"]
        WriteSummary["summary ရှိလျှင် ရေးသည်<br/>file_.flush() -> file_.close()<br/>idle_ = true -> idle_cv_.notify_all()<br/>Thread Exit"]
    end

    Open -->|"Opened"| WaitWork
    Enqueue -->|"Async Push"| SharedQueue
    Close -->|"Stop Signal"| SharedQueue
    SharedQueue -->|"Wake up"| WaitWork
    WaitWork --> SwapBatch --> WriteBatch --> CheckStop
    CheckStop -- "No" --> NotifyIdle --> WaitWork
    CheckStop -- "Yes" --> WriteSummary
    NotifyIdle -.->|"Unblock"| WaitIdle
    WriteSummary -.->|"join() ပြီးဆုံး"| Close

    classDef caller fill:#0d47a1,stroke:#00e5ff,color:#ffffff;
    classDef shared fill:#4a148c,stroke:#ea80fc,color:#ffffff;
    classDef worker fill:#1b5e20,stroke:#00c853,color:#ffffff;
    classDef decision fill:#e65100,stroke:#ff9100,color:#ffffff;

    class Open,Enqueue,WaitIdle,Close caller;
    class SharedQueue shared;
    class WaitWork,SwapBatch,WriteBatch,NotifyIdle,WriteSummary worker;
    class CheckStop decision;
```

### $\color{cyan}{\text{အဓိက အစိတ်အပိုင်းများ}}$

| Method | Thread Behavior | တာဝန် |
|---|---|---|
| `ensure_open(path, header)` | Synchronous | ဖိုင်ကို ပထမဆုံးအကြိမ် ဖွင့်သည်၊ `header` ရေးပြီး flush လုပ်ကာ background writer thread ကို စတင်ပေးသည်။ (`Opened`, `AlreadyOpen`, `Failed` ပြန်ပေးသည်) |
| `enqueue_row(row)` | Asynchronous (Non-blocking I/O) | `row` string ကို `queue_` ထဲသို့ `std::move` ဖြင့် ထည့်ပြီး writer thread ကို နှိုးပေးသည်။ Disk I/O ကို မစောင့်ပါ။ |
| `wait_idle()` | Synchronous wait | လက်ရှိ `queue_` ထဲရှိ row အားလုံး ရေးပြီး flush ဖြစ်သည်အထိ စောင့်ပေးသည် (test/diagnostic အတွက်သုံးသည်)။ |
| `close(summary)` | Synchronous join | လက်ကျန် row အားလုံးကို ရေးစေပြီး `summary` ထည့်သွင်းကာ ဖိုင်ပိတ်၍ background thread ပြီးဆုံးသည်အထိ `join()` လုပ်သည်။ |
| `has_error()` | Lock-free (`std::atomic`) | Header သို့မဟုတ် row write/flush တွင် stream error တက်ထားခြင်း ရှိ/မရှိ စစ်ဆေးသည်။ |

## $\color{red}{\text{C++ Code Examples}}$

### $\color{cyan}{\text{၁။ အခြေခံ အသုံးပြုနည်း}}$

```cpp
#include "ct_follower_png/csv_writer.hpp"

#include <sstream>
#include <stdexcept>

void example_csv_logging()
{
    ct_follower_png::CsvWriter writer;

    // 1. ဖိုင်ဖွင့်ပြီး Header ရေးခြင်း (တစ်ကြိမ်သာ ဖွင့်သည်)
    const auto open_res = writer.ensure_open(
        "/tmp/flight_telemetry.csv",
        "time_s,stage,vx,vy,vz,wz");

    if (open_res == ct_follower_png::CsvWriter::OpenResult::Failed || writer.has_error()) {
        throw std::runtime_error("Failed to open or write CSV header");
    }

    // 2. Real-time loop အတွင်းမှ row များကို Non-blocking ဖြင့် ပို့ခြင်း
    for (int i = 0; i < 3; ++i) {
        std::ostringstream row;
        row << (i * 0.01) << ",INTERCEPT,1.50,0.00,-0.20,0.05";
        writer.enqueue_row(row.str());
    }

    // 3. Summary ထည့်သွင်းပြီး ဖိုင်နှင့် background thread ကို ပိတ်သိမ်းခြင်း
    writer.close("# Mission summary: completed=true, total_rows=3\n");

    if (writer.has_error()) {
        throw std::runtime_error("Error occurred while flushing CSV file");
    }
}
```

### $\color{cyan}{\text{၂။ Follower Class အတွင်း ထည့်သွင်းအသုံးပြုပုံ}}$

```cpp
#include "ct_follower_png/csv_writer.hpp"
#include <string>

class TelemetryRecorder
{
public:
    explicit TelemetryRecorder(std::string csv_path)
        : csv_path_(std::move(csv_path)) {}

    ~TelemetryRecorder()
    {
        if (csv_writer_.is_open()) {
            csv_writer_.close("# End of session\n");
        }
    }

    bool record_step(const std::string &csv_row)
    {
        const auto res = csv_writer_.ensure_open(csv_path_, "timestamp,x,y,z");
        if (res == ct_follower_png::CsvWriter::OpenResult::Failed) {
            return false;
        }
        csv_writer_.enqueue_row(csv_row);
        return !csv_writer_.has_error();
    }

private:
    std::string csv_path_;
    ct_follower_png::CsvWriter csv_writer_;
};
```

References:
- [`include/ct_follower_png/csv_writer.hpp`](../include/ct_follower_png/csv_writer.hpp)
- [`src/csv_writer.cc`](./csv_writer.cc)
- [`src/px4_multirotor_follower.cc`](./px4_multirotor_follower.cc)
- [`test/test_csv_writer.cpp`](../test/test_csv_writer.cpp)
