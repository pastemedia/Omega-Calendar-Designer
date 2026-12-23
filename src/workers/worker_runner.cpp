#include "workers/worker_runner.hpp"

#include <chrono>
#include <filesystem>

#if defined(__unix__) || defined(__APPLE__)
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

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

WorkerResult WorkerRunner::run(const WorkerSpec& spec, const std::vector<std::string>& args) {
    if (!probeExecutable(spec.executablePath)) {
        return describeUnavailable(spec, "Executable not found: " + spec.executablePath);
    }

#if defined(__unix__) || defined(__APPLE__)
    int outPipe[2] = {-1, -1};
    int errPipe[2] = {-1, -1};
    if (::pipe(outPipe) != 0 || ::pipe(errPipe) != 0) {
        if (outPipe[0] >= 0) ::close(outPipe[0]);
        if (outPipe[1] >= 0) ::close(outPipe[1]);
        if (errPipe[0] >= 0) ::close(errPipe[0]);
        if (errPipe[1] >= 0) ::close(errPipe[1]);
        return describeUnavailable(spec, "Failed to create pipes");
    }

    pid_t pid = ::fork();
    if (pid < 0) {
        ::close(outPipe[0]); ::close(outPipe[1]);
        ::close(errPipe[0]); ::close(errPipe[1]);
        return describeUnavailable(spec, "fork() failed");
    }

    if (pid == 0) {
        ::dup2(outPipe[1], STDOUT_FILENO);
        ::dup2(errPipe[1], STDERR_FILENO);
        ::close(outPipe[0]); ::close(outPipe[1]);
        ::close(errPipe[0]); ::close(errPipe[1]);

        std::vector<char*> argv;
        argv.reserve(args.size() + 2);
        argv.push_back(const_cast<char*>(spec.executablePath.c_str()));
        for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);

        ::execv(spec.executablePath.c_str(), argv.data());
        _exit(127);
    }

    ::close(outPipe[1]);
    ::close(errPipe[1]);
    ::fcntl(outPipe[0], F_SETFL, O_NONBLOCK);
    ::fcntl(errPipe[0], F_SETFL, O_NONBLOCK);

    WorkerResult res;
    res.launched = true;

    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(100, spec.timeoutMs));
    bool outOpen = true;
    bool errOpen = true;
    char buf[4096];

    while (outOpen || errOpen) {
        auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            res.timedOut = true;
            res.error = "Worker timed out after " + std::to_string(spec.timeoutMs) + " ms";
            ::kill(pid, SIGKILL);
            break;
        }
        int remMs = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
        struct pollfd fds[2];
        int nfds = 0;
        if (outOpen) fds[nfds++] = {outPipe[0], POLLIN, 0};
        if (errOpen) fds[nfds++] = {errPipe[0], POLLIN, 0};
        if (nfds == 0) break;

        int pr = ::poll(fds, static_cast<nfds_t>(nfds), std::min(remMs, 200));
        if (pr < 0 && errno == EINTR) continue;

        auto drain = [&](int fd, std::string& dst, bool& openFlag) {
            while (true) {
                ssize_t n = ::read(fd, buf, sizeof(buf));
                if (n > 0) dst.append(buf, static_cast<size_t>(n));
                else if (n == 0) { openFlag = false; break; }
                else {
                    if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) openFlag = false;
                    break;
                }
            }
        };
        if (outOpen) drain(outPipe[0], res.stdoutLog, outOpen);
        if (errOpen) drain(errPipe[0], res.stderrLog, errOpen);
    }

    ::close(outPipe[0]);
    ::close(errPipe[0]);

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (WIFEXITED(status)) res.exitCode = WEXITSTATUS(status);
    else if (WIFSIGNALED(status)) res.exitCode = 128 + WTERMSIG(status);
    return res;
#else
    (void)args;
    return describeUnavailable(spec, "Subprocess execution not yet implemented on this platform");
#endif
}

} // namespace omega::workers
