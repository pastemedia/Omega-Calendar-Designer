#pragma once

#include <string>
#include <vector>

namespace omega::workers {

struct WorkerSpec {
    std::string id;
    std::string executablePath;
    int timeoutMs = 60000;
};

struct WorkerResult {
    bool launched = false;
    bool timedOut = false;
    bool cancelled = false;
    int exitCode = -1;
    std::string stdoutLog;
    std::string stderrLog;
    std::string error;
};

class WorkerRunner {
public:
    static bool probeExecutable(const std::string& path);
    static WorkerResult describeUnavailable(const WorkerSpec& spec, const std::string& reason);
};

} // namespace omega::workers
