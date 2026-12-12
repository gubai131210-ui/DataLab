#pragma once

#include <atomic>

namespace datalab::domain::statistics {

class AnalysisCancelled final {};

inline thread_local const std::atomic<bool>* analysis_cancelled = nullptr;

class AnalysisCancellationScope final {
public:
    explicit AnalysisCancellationScope(const std::atomic<bool>& cancelled)
        : previous_(analysis_cancelled)
    {
        analysis_cancelled = &cancelled;
    }

    ~AnalysisCancellationScope() { analysis_cancelled = previous_; }
    AnalysisCancellationScope(const AnalysisCancellationScope&) = delete;
    AnalysisCancellationScope& operator=(const AnalysisCancellationScope&) = delete;

private:
    const std::atomic<bool>* previous_;
};

inline void check_analysis_cancellation()
{
    if (analysis_cancelled != nullptr && analysis_cancelled->load(std::memory_order_relaxed)) {
        throw AnalysisCancelled{};
    }
}

}  // namespace datalab::domain::statistics
