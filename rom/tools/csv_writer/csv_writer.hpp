#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>

namespace rom::tools
{

// Portable, ROS-independent background CSV writer.
//
// `ensure_open()` performs the (one-time, rare) file-open synchronously on
// the calling thread, so open failures are reported immediately and are
// never retried. Every subsequent row is handed to a dedicated writer
// thread via `enqueue_row()`, which only locks a mutex to push a string and
// never blocks on disk I/O — safe to call from a real-time control loop.
// `close()` drains all pending rows, appends an optional summary, flushes,
// closes the file and joins the writer thread.
class CsvWriter
{
public:
    enum class OpenResult { AlreadyOpen, Opened, Failed };

    CsvWriter() = default;
    ~CsvWriter();

    CsvWriter(const CsvWriter &) = delete;
    CsvWriter &operator=(const CsvWriter &) = delete;

    // Idempotent: the file-open itself is attempted at most once for the
    // lifetime of this object. `header` is written once, immediately after
    // a successful open.
    OpenResult ensure_open(const std::string &path, const std::string &header);

    bool is_open() const { return open_succeeded_; }

    // Hands `row` to the background writer thread. Never blocks on disk
    // I/O. No-op if ensure_open() has not already succeeded.
    void enqueue_row(std::string row);

    // True once the writer thread has observed a write/flush failure.
    // Sticky for the lifetime of the object (does not clear itself).
    bool has_error() const { return error_.load(std::memory_order_acquire); }

    // Drains pending rows, writes `summary` (may be empty/multi-line),
    // flushes, closes the file and joins the writer thread. Safe to call at
    // most once; the destructor calls it automatically (with no summary) if
    // the caller never did.
    void close(const std::string &summary = {});

    // Test/diagnostic helper: blocks the calling thread until every row
    // enqueued so far has been written and flushed by the writer thread.
    // Not used by the real-time enqueue_row() path.
    void wait_idle() const;

private:
    void writer_thread_main();

    std::ofstream file_;
    bool attempted_ = false;
    bool open_succeeded_ = false;

    std::thread thread_;
    mutable std::mutex mutex_;
    mutable std::condition_variable cv_;
    mutable std::condition_variable idle_cv_;
    std::deque<std::string> queue_;
    bool stop_requested_ = false;
    bool idle_ = true;
    std::string pending_summary_;
    bool closed_ = false;
    std::atomic<bool> error_{false};
};

}  // namespace rom::tools
