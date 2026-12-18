// Two processes talking in lines over pipes: the viewer starts the info panel as a child and the two keep each other
// up to date. POSIX only.
#pragma once
#include <csignal>
#include <fcntl.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

// Complete lines that have arrived on a non-blocking pipe; open turns false once the other end has closed it.
inline std::vector<std::string> readLines(int fd, std::string& buf, bool& open) {
    char chunk[4096];
    ssize_t n;
    while ((n = read(fd, chunk, sizeof chunk)) > 0) buf.append(chunk, n);
    if (n == 0) open = false;  // closed; -1 only means nothing more for now
    std::vector<std::string> lines;
    for (size_t nl; (nl = buf.find('\n')) != buf.npos; buf.erase(0, nl + 1)) lines.push_back(buf.substr(0, nl));
    return lines;
}

struct Child {
    pid_t pid = -1;
    int to = -1, from = -1;  // its stdin, its stdout
    std::string buf;

    void start(std::vector<std::string> args) {  // runs this same program with args
        int in[2], out[2];
        if (pipe(in) || pipe(out)) return;
        if ((pid = fork()) == 0) {
            dup2(in[0], 0), dup2(out[1], 1);
            for (int fd : {in[0], in[1], out[0], out[1]}) close(fd);
            std::vector<char*> argv = {(char*)"viewer"};
            for (auto& a : args) argv.push_back(a.data());
            argv.push_back(nullptr);
            execv("/proc/self/exe", argv.data());
            _exit(1);
        }
        close(in[0]), close(out[1]);
        to = in[1], from = out[0];
        fcntl(to, F_SETFL, O_NONBLOCK), fcntl(from, F_SETFL, O_NONBLOCK);
        signal(SIGPIPE, SIG_IGN);  // writing to a panel that has closed is not fatal
    }
    bool running() {
        if (pid > 0 && waitpid(pid, nullptr, WNOHANG) != 0) close(to), close(from), pid = -1;  // it has exited
        return pid > 0;
    }
    void send(const std::string& line) { if (write(to, (line + "\n").data(), line.size() + 1) < 0) {} }  // dropped if the pipe is full
    std::vector<std::string> receive() { bool open = true; return readLines(from, buf, open); }
    void stop() { if (running()) kill(pid, SIGTERM), waitpid(pid, nullptr, 0), close(to), close(from), pid = -1; }
};
