#include "rom/tools/csv_writer/csv_writer.hpp"

namespace rom::tools
{

CsvWriter::~CsvWriter()
{
    close();
}

CsvWriter::OpenResult CsvWriter::ensure_open(const std::string &path, const std::string &header)
{
    if (attempted_) {
        return open_succeeded_ ? OpenResult::AlreadyOpen : OpenResult::Failed;
    }
    attempted_ = true;
    file_.open(path, std::ios::out);
    open_succeeded_ = file_.is_open();
    if (!open_succeeded_) {
        return OpenResult::Failed;
    }
    file_ << header << "\n";
    file_.flush();
    if (!file_) {
        error_.store(true, std::memory_order_release);
    }
    thread_ = std::thread(&CsvWriter::writer_thread_main, this);
    return OpenResult::Opened;
}

void CsvWriter::enqueue_row(std::string row)
{
    if (!open_succeeded_) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        queue_.push_back(std::move(row));
        idle_ = false;
    }
    cv_.notify_one();
}

void CsvWriter::close(const std::string &summary)
{
    if (closed_) return;
    closed_ = true;
    if (!open_succeeded_) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pending_summary_ = summary;
        stop_requested_ = true;
    }
    cv_.notify_one();
    if (thread_.joinable()) {
        thread_.join();
    }
}

void CsvWriter::wait_idle() const
{
    std::unique_lock<std::mutex> lock(mutex_);
    idle_cv_.wait(lock, [this] { return idle_; });
}

void CsvWriter::writer_thread_main()
{
    for (;;) {
        std::deque<std::string> batch;
        bool stop = false;
        std::string summary;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this] { return !queue_.empty() || stop_requested_; });
            batch.swap(queue_);
            if (stop_requested_ && queue_.empty()) {
                stop = true;
                summary = pending_summary_;
            }
        }

        for (const auto &row : batch) {
            file_ << row << "\n";
        }
        if (!batch.empty()) {
            file_.flush();
            if (!file_) {
                error_.store(true, std::memory_order_release);
            }
        }

        if (stop) {
            if (!summary.empty()) {
                file_ << summary;
            }
            file_.flush();
            if (!file_) {
                error_.store(true, std::memory_order_release);
            }
            file_.close();
            {
                std::lock_guard<std::mutex> lock(mutex_);
                idle_ = true;
            }
            idle_cv_.notify_all();
            return;
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (queue_.empty()) {
                idle_ = true;
                idle_cv_.notify_all();
            }
        }
    }
}

}  // namespace ct_follower_png
