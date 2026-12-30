#include "parallel_runner.hpp"

#include <omp.h>

#include <cstddef>
#include <exception>
#include <stdexcept>
#include <vector>

namespace hpc {
namespace {

// MSVC's default /openmp mode is OpenMP 2.0 and only has the older call.
#if defined(_OPENMP) && _OPENMP >= 200805
int nesting() { return omp_get_max_active_levels(); }
void set_nesting(int value) { omp_set_max_active_levels(value); }
constexpr int kNoNesting = 1;
#else
int nesting() { return omp_get_nested(); }
void set_nesting(int value) { omp_set_nested(value); }
constexpr int kNoNesting = 0;
#endif

// Restores the caller's OpenMP settings, also when a task throws.
class OpenMpSettings {
public:
    OpenMpSettings() : threads_(omp_get_max_threads()), dynamic_(omp_get_dynamic()), nesting_(nesting()) {
        omp_set_dynamic(0);
        set_nesting(kNoNesting);
    }
    ~OpenMpSettings() {
        omp_set_num_threads(threads_);
        omp_set_dynamic(dynamic_);
        set_nesting(nesting_);
    }
    OpenMpSettings(const OpenMpSettings&) = delete;
    OpenMpSettings& operator=(const OpenMpSettings&) = delete;

private:
    int threads_, dynamic_, nesting_;
};

// An exception must not leave an OpenMP region, so it is stored per task.
void run_one(int index, const Task& task, std::vector<std::exception_ptr>& errors) {
    try {
        task(index);
    } catch (...) {
        errors[static_cast<std::size_t>(index)] = std::current_exception();
    }
}

void rethrow_first(const std::vector<std::exception_ptr>& errors) {
    for (const auto& error : errors)
        if (error) std::rethrow_exception(error);
}

} // namespace

void run_sequential(int count, const Task& task) {
    if (count < 0) throw std::invalid_argument("task count must be nonnegative");
    const OpenMpSettings settings;
    omp_set_num_threads(1); // otherwise the simulator would parallelize its own loops
    std::vector<std::exception_ptr> errors(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) run_one(i, task, errors);
    rethrow_first(errors);
}

void run_openmp(int count, int threads, const Task& task, Schedule schedule) {
    if (schedule.policy != Policy::Static && schedule.chunk < 1) throw std::invalid_argument("invalid chunk");
    if (threads == 1) return run_sequential(count,task);
    if (count < 0 || threads < 1) throw std::invalid_argument("invalid task or thread count");
    const OpenMpSettings settings;
    std::vector<std::exception_ptr> errors(static_cast<std::size_t>(count));
    // All workers enter the same branch. No change to the caller's schedule ICV.
    int actual = 0;
#pragma omp parallel num_threads(threads)
    {
#pragma omp single
        actual = omp_get_num_threads();
        if (schedule.policy == Policy::Static) {
#pragma omp for schedule(static)
            for (int i = 0; i < count; ++i) run_one(i, task, errors);
        } else if (schedule.policy == Policy::Guided) {
#pragma omp for schedule(guided, schedule.chunk)
            for (int i = 0; i < count; ++i) run_one(i, task, errors);
        } else {
#pragma omp for schedule(dynamic, schedule.chunk)
            for (int i = 0; i < count; ++i) run_one(i, task, errors);
        }
    }
    if (actual != threads) throw std::runtime_error("OpenMP returned a different number of threads");
    rethrow_first(errors);
}

void run_tasks(int count, int threads, const Task& task, Schedule schedule) {
    run_openmp(count, threads, task, schedule);
}

int hardware_threads() { return omp_get_num_procs(); }

} // namespace hpc
