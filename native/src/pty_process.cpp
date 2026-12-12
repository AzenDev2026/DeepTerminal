#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
/* PTY child process: forkpty + execvpe, a reader thread and a byte queue. */
#include "pty_process.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <pty.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

namespace dt {
namespace {

std::vector<char *> make_argv(const std::vector<std::string> &values) {
    std::vector<char *> result;
    result.reserve(values.size() + 1);
    for (const auto &value : values) {
        result.push_back(const_cast<char *>(value.c_str()));
    }
    result.push_back(nullptr);
    return result;
}

int wait_status_to_code(int status) {
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return -WTERMSIG(status);
    }
    return 0;
}

} // namespace

Pty *Pty::spawn(const std::vector<std::string> &argv,
                const std::string &cwd,
                const std::vector<std::string> &environment,
                int rows, int columns, bool echo_off,
                std::string &error) {
    if (argv.empty()) {
        error = "empty command";
        return nullptr;
    }

    struct winsize size {};
    size.ws_row = static_cast<unsigned short>(std::max(1, rows));
    size.ws_col = static_cast<unsigned short>(std::max(1, columns));

    auto child_argv = make_argv(argv);
    auto child_env = make_argv(environment);

    int master = -1;
    pid_t pid = forkpty(&master, nullptr, nullptr, &size);
    if (pid < 0) {
        error = std::string("forkpty failed: ") + std::strerror(errno);
        return nullptr;
    }

    if (pid == 0) {
        /* Child: forkpty() already created a session and controlling tty. */
        if (!cwd.empty()) {
            if (chdir(cwd.c_str()) != 0) {
                /* Keep going: the shell can still start in $HOME. */
            }
        }
        if (echo_off) {
            struct termios attributes {};
            if (tcgetattr(STDIN_FILENO, &attributes) == 0) {
                attributes.c_lflag &= static_cast<tcflag_t>(~ECHO);
                tcsetattr(STDIN_FILENO, TCSANOW, &attributes);
            }
        }
        execvpe(child_argv[0], child_argv.data(), child_env.data());
        char message[512];
        int length = std::snprintf(message, sizeof(message),
                                   "[DeepTerminal] cannot start %s: %s\r\n",
                                   child_argv[0], std::strerror(errno));
        if (length > 0) {
            ssize_t ignored = ::write(STDERR_FILENO, message,
                                      static_cast<size_t>(length));
            (void)ignored;
        }
        _exit(127);
    }

    auto *pty = new Pty();
    pty->fd_ = master;
    pty->pid_ = static_cast<int>(pid);
    int flags = fcntl(master, F_GETFD);
    if (flags >= 0) {
        fcntl(master, F_SETFD, flags | FD_CLOEXEC);
    }
    pty->reader_ = std::thread(&Pty::reader_loop, pty);
    return pty;
}

Pty::~Pty() {
    terminate();
    if (reader_.joinable()) {
        reader_.join();
    }
}

void Pty::reader_loop() {
    char buffer[65536];
    for (;;) {
        ssize_t count = ::read(fd_, buffer, sizeof(buffer));
        if (count > 0) {
            std::lock_guard<std::mutex> lock(mutex_);
            queue_.emplace_back(buffer, static_cast<size_t>(count));
            queued_bytes_ += static_cast<size_t>(count);
            while (queued_bytes_ > kQueueLimit && queue_.size() > 1) {
                queued_bytes_ -= queue_.front().size();
                queue_.pop_front();
            }
            continue;
        }
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
                continue;
            }
        }
        break;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }

    int status = 0;
    while (pid_ > 0) {
        pid_t result = waitpid(pid_, &status, 0);
        if (result == pid_) {
            break;
        }
        if (result < 0 && errno != EINTR) {
            break;
        }
    }
    exit_code_ = wait_status_to_code(status);
    exited_.store(true);
}

int Pty::read(char *buffer, int capacity) {
    if (buffer == nullptr || capacity <= 0) {
        return 0;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (queue_.empty()) {
        return 0;
    }
    int copied = 0;
    while (!queue_.empty() && copied < capacity) {
        std::string &front = queue_.front();
        size_t want = static_cast<size_t>(capacity - copied);
        size_t take = std::min(want, front.size());
        std::memcpy(buffer + copied, front.data(), take);
        copied += static_cast<int>(take);
        queued_bytes_ -= take;
        if (take == front.size()) {
            queue_.pop_front();
        } else {
            front.erase(0, take);
        }
    }
    return copied;
}

int Pty::write(const char *data, int length) {
    if (data == nullptr || length <= 0) {
        return 0;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (fd_ < 0) {
        return 0;
    }
    int written = 0;
    while (written < length) {
        ssize_t count = ::write(fd_, data + written,
                                static_cast<size_t>(length - written));
        if (count > 0) {
            written += static_cast<int>(count);
            continue;
        }
        if (count < 0 && errno == EINTR) {
            continue;
        }
        break;
    }
    return written;
}

void Pty::resize(int rows, int columns) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (fd_ < 0) {
        return;
    }
    struct winsize size {};
    size.ws_row = static_cast<unsigned short>(std::max(1, rows));
    size.ws_col = static_cast<unsigned short>(std::max(1, columns));
    ioctl(fd_, TIOCSWINSZ, &size);
}


void Pty::terminate() {
    if (exited_.load()) {
        return;
    }
    if (closing_.exchange(true)) {
        return;
    }
    int pid = pid_;
    if (pid > 0) {
        pid_t group = getpgid(pid);
        if (group > 0) {
            killpg(group, SIGHUP);
        } else {
            kill(pid, SIGTERM);
        }
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }
    if (pid > 0) {
        /* A pidfd pins the identity of the child, so the delayed SIGKILL
           can never hit an unrelated process after pid reuse. */
#if defined(SYS_pidfd_open) && defined(SYS_pidfd_send_signal)
        int pidfd = static_cast<int>(syscall(SYS_pidfd_open, pid, 0));
        if (pidfd >= 0) {
            std::thread([pidfd]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(400));
                syscall(SYS_pidfd_send_signal, pidfd, SIGKILL, nullptr, 0);
                ::close(pidfd);
            }).detach();
        } else {
            pid_t group = getpgid(pid);
            if (group > 0) {
                killpg(group, SIGKILL);
            } else {
                kill(pid, SIGKILL);
            }
        }
#else
        pid_t group = getpgid(pid);
        if (group > 0) {
            killpg(group, SIGKILL);
        } else {
            kill(pid, SIGKILL);
        }
#endif
    }
}

bool Pty::alive() const {
    if (exited_.load() || pid_ <= 0) {
        return false;
    }
    return kill(pid_, 0) == 0;
}

} // namespace dt
