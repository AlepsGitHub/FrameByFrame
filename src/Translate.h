// FrameByFrame - caption translation (online, MyMemory translation service)
#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace tr {

struct Lang { const char* code; const char* name; };
const std::vector<Lang>& languages();

// Pull the translated text out of a MyMemory JSON reply ("" if not found).
std::string parseReply(const std::string& json);
std::string urlEncode(const std::string& s);
// Group lines into requests of at most maxChars (joined with newlines).
std::vector<std::vector<int>> batches(const std::vector<std::string>& lines, size_t maxChars);

class Job {
public:
    ~Job();
    bool start(const std::vector<std::string>& lines, const std::string& from, const std::string& to, const std::string& email, const std::string& tmpDir);
    bool running() const { return running_; }
    bool finished() const { return finished_; }
    float progress() const { return progress_; }
    std::string error() const { std::lock_guard<std::mutex> l(m_); return err_; }
    std::vector<std::string> results() { std::lock_guard<std::mutex> l(m_); return out_; }
    void reset();

private:
    std::thread th_;
    std::atomic<bool> running_{false}, finished_{false}, cancel_{false};
    std::atomic<float> progress_{0};
    mutable std::mutex m_;
    std::string err_;
    std::vector<std::string> out_;
};

}  // namespace tr
