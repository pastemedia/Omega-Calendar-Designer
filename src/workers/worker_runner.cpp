#include "workers/worker_runner.hpp"

#include <filesystem>

namespace omega::workers {

bool WorkerRunner::probeExecutable(const std::string& path) {
    if (path.empty()) return false;
    std::error_code ec;
    return std::filesystem::exists(path, ec) && std::filesystem::is_regular_file(path, ec);
}

WorkerResult WorkerRunner::describeUnavailable(const WorkerSpec& spec, const std::string& reason) {
    WorkerResult res;
    res.launched = false;
    res.exitCode = -1;
    res.error = "Worker '" + spec.id + "' unavailable: " + reason;
    return res;
}

} // namespace omega::workers
