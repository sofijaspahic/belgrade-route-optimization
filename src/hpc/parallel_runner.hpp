#pragma once

#include <functional>

namespace hpc {

// Calls task(0), ..., task(count - 1). Tasks must be independent and write only
// to their own slot. Both runners keep the simulator's own OpenMP loops on one
// thread, so N outer threads never become N x M. If tasks fail, the exception
// of the lowest index is rethrown after the loop.
using Task = std::function<void(int index)>;
enum class Policy { Static, Dynamic, Guided };
struct Schedule {
    Policy policy = Policy::Dynamic;
    int chunk = 1; // static uses the default contiguous partition
};

void run_sequential(int count, const Task& task);
void run_openmp(int count, int threads, const Task& task, Schedule schedule = {});
void run_tasks(int count, int threads, const Task& task, Schedule schedule = {}); // sequential when threads == 1

int hardware_threads();

} // namespace hpc
