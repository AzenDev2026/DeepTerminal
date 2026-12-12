/* Pseudo-terminal child process for the native core. */
#ifndef DEEPTERMINAL_PTY_H
#define DEEPTERMINAL_PTY_H

#include <atomic>
#include <cstddef>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace dt {

class Pty {
public:
    static Pty *spawn(const std::vector<std::string> &argv,
                      const std::string &cwd,
                      const std::vector<std::string> &environment,
                      int rows, int columns, bool echo_off,
                      std::string &error);

    ~Pty();

    Pty(const Pty &) = delete;
    Pty &operator=(const Pty &) = delete;

    int read(char *buffer, int capacity);
    int write(const char *data, int length);
    void resize(int rows, int columns);
    void terminate();

    int pid() const { return pid_; }
    bool alive() const;
    bool exited() const { return exited_.load(); }
    int exit_code() const { return exit_code_; }

private:
    Pty() = default;
    void reader_loop();

    int fd_ = -1;
    int pid_ = -1;
    mutable std::mutex mutex_;
    std::deque<std::string> queue_;
    size_t queued_bytes_ = 0;
    std::atomic<bool> exited_{false};
    std::atomic<bool> closing_{false};
    int exit_code_ = 0;
    std::thread reader_;
    static constexpr size_t kQueueLimit = 8 * 1024 * 1024;
};

} // namespace dt

#endif /* DEEPTERMINAL_PTY_H */
