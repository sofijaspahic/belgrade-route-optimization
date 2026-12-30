#include "parallel_runner.hpp"
#include <exception>
#include <omp.h>
#include <stdexcept>
#include <vector>

namespace hpc {
void run_batch(int count, int threads, const std::function<void(int)>& execute) {
    if (count < 1 || threads < 1 || threads > count || omp_in_parallel())
        throw std::invalid_argument("invalid batch or thread count");
    if (threads == 1) {
        for (int i = 0; i < count; ++i) execute(i);
        return;
    }
    std::vector<std::exception_ptr> errors(count);
    int workers = 0;
#pragma omp parallel num_threads(threads)
    {
#pragma omp single
        workers = omp_get_num_threads();
#pragma omp for schedule(dynamic, 1)
        for (int i = 0; i < count; ++i) {
            try { execute(i); }
            catch (...) { errors[i] = std::current_exception(); }
        }
    }
    if (workers != threads) throw std::runtime_error("OpenMP supplied fewer threads than requested");
    for (const auto& error : errors) if (error) std::rethrow_exception(error);
}
} // namespace hpc
