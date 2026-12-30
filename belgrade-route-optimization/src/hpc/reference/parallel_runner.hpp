#pragma once
#include <functional>

namespace hpc {
// Each index owns its result slot and output directory.
void run_batch(int count, int threads, const std::function<void(int)>& execute);
} // namespace hpc
