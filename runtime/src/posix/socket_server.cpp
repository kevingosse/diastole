// The control pipe on systems with Unix sockets.
#include "../line_server.h"

#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <mutex>
#include <set>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "../core/sha256.h"

namespace dia {

namespace {

constexpr size_t kChunk = 64 * 1024;

class Descriptor {
 public:
  Descriptor() = default;
  explicit Descriptor(int fd) : fd_(fd) {}
  Descriptor(Descriptor&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
  Descriptor& operator=(Descriptor&& other) noexcept {
    std::swap(fd_, other.fd_);
    return *this;
  }
  ~Descriptor() {
    if (fd_ >= 0) close(fd_);
  }
  int get() const { return fd_; }
  explicit operator bool() const { return fd_ >= 0; }

 private:
  int fd_ = -1;
};

// Not inherited by programs that the app starts, and never waits.
void prepare(int fd) {
  fcntl(fd, F_SETFD, FD_CLOEXEC);
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
#ifdef SO_NOSIGPIPE
  const int on = 1;
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
}

bool is_current_user(int fd) {
#ifdef __linux__
  ucred peer{};
  socklen_t size = sizeof peer;
  return getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &size) == 0 && peer.uid == geteuid();
#else
  uid_t user = 0;
  gid_t group = 0;
  return getpeereid(fd, &user, &group) == 0 && user == geteuid();
#endif
}

// A folder that belongs to the user alone.
std::string private_folder() {
#ifdef __APPLE__
  char path[1024];
  const size_t size = confstr(_CS_DARWIN_USER_TEMP_DIR, path, sizeof path);
  if (size > 0 && size <= sizeof path) return path;
#else
  if (const char* path = std::getenv("XDG_RUNTIME_DIR"); path && *path) return std::string(path) + "/";
#endif
  return {};
}

// Apps that crashed leave their sockets behind.
void remove_stale(const std::string& folder) {
  constexpr std::string_view kStart = "diastole.";
  std::error_code ec;
  for (std::filesystem::directory_iterator entry(folder, ec), end; !ec && entry != end; entry.increment(ec)) {
    const std::string name = entry->path().filename().string();
    if (!name.starts_with(kStart) || !name.ends_with(".sock")) continue;
    const auto process = static_cast<pid_t>(std::strtol(name.c_str() + kStart.size(), nullptr, 10));
    if (process > 0 && kill(process, 0) != 0 && errno == ESRCH) unlink(entry->path().c_str());
  }
}

// The addresses that this process listens on. A file with such a name that isn't in here was left by one that crashed.
std::mutex g_mutex;
std::set<std::string> g_in_use;

// Everything here runs on the server's thread, unless it says otherwise.
class SocketServer final : public LineServer {
 public:
  explicit SocketServer(OnLine on_line) : on_line_(std::move(on_line)) {}

  ~SocketServer() override {  // caller's thread
    if (thread_.joinable()) {
      ending_ = true;
      wake();
      thread_.join();
    }
    if (path_.empty()) return;
    unlink(path_.c_str());
    std::lock_guard lock(g_mutex);
    g_in_use.erase(path_);
  }

  // Before the thread runs, so that the caller hears about problems.
  bool open(const std::string& app_id, std::string& error) {
    const std::string folder = private_folder();
    if (folder.empty()) return fail(error, "this user has no private folder for it");
    remove_stale(folder);
    // These names have to be short, and app ids don't.
    const std::string path = folder + "diastole." + std::to_string(getpid()) + "." + sha256_hex(app_id).substr(0, 8) + ".sock";
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= sizeof address.sun_path) return fail(error, "the path of the user's private folder is too long: " + folder);
    std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
    {
      std::lock_guard lock(g_mutex);
      if (!g_in_use.insert(path).second) return fail(error, "another view of this app has it already");
    }
    path_ = path;
    unlink(path.c_str());

    int ends[2];
    listener_ = Descriptor(socket(AF_UNIX, SOCK_STREAM, 0));
    if (!listener_ || pipe(ends) != 0) return fail(error, std::strerror(errno));
    wake_read_ = Descriptor(ends[0]);
    wake_write_ = Descriptor(ends[1]);
    for (const Descriptor* d : {&listener_, &wake_read_, &wake_write_}) prepare(d->get());
    // Nobody can connect before listen(), so the rights are there in time.
    if (bind(listener_.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0 || chmod(path.c_str(), 0600) != 0 ||
        listen(listener_.get(), 16) != 0)
      return fail(error, std::strerror(errno));
    thread_ = std::thread([this] { run(); });
    return true;
  }

  const std::string& address() const override { return path_; }

  void send(uint64_t client, std::string line) override {  // any thread
    line += '\n';
    std::lock_guard lock(mutex_);
    outbox_.push_back({client, std::move(line)});
    wake();
  }

 private:
  struct Client {
    uint64_t number;
    Descriptor socket;
    std::string in, out;
    size_t sent = 0;  // of `out`
    bool gone = false;
  };
  struct Message {
    uint64_t client;
    std::string text;
  };

  static bool fail(std::string& error, std::string why) {
    error = std::move(why);
    return false;
  }

  // Any thread. If the pipe is full, the server hasn't handled an earlier call yet, and that's just as good.
  void wake() { [[maybe_unused]] const auto written = write(wake_write_.get(), "", 1); }

  void run() {
#ifdef __APPLE__
    pthread_setname_np("Diastole control pipe");
#endif
    std::vector<pollfd> watched;
    for (;;) {
      watched.clear();
      watched.push_back({wake_read_.get(), POLLIN, 0});
      watched.push_back({clients_.size() < kMaxClients ? listener_.get() : -1, POLLIN, 0});
      for (const Client& c : clients_) watched.push_back({c.socket.get(), static_cast<short>(c.out.empty() ? POLLIN : POLLIN | POLLOUT), 0});
      if (poll(watched.data(), static_cast<nfds_t>(watched.size()), -1) < 0 && errno != EINTR) return;

      for (size_t i = 0; i < clients_.size(); ++i) {
        const short happened = watched[i + 2].revents;
        if (happened & (POLLIN | POLLHUP | POLLERR)) read_from(clients_[i]);
        if (happened & POLLOUT) write_to(clients_[i]);
      }
      if (watched[0].revents) handle_wake_up();
      if (ending_) return;
      if (watched[1].revents) accept_one();
      std::erase_if(clients_, [](const Client& c) { return c.gone; });
    }
  }

  void handle_wake_up() {
    char ignored[256];
    while (read(wake_read_.get(), ignored, sizeof ignored) > 0) {}
    std::deque<Message> messages;
    {
      std::lock_guard lock(mutex_);
      messages.swap(outbox_);
    }
    for (Message& m : messages)
      for (Client& c : clients_) {
        if (c.number != m.client || c.gone) continue;
        c.out += m.text;
        write_to(c);
      }
  }

  void accept_one() {
    Descriptor socket(accept(listener_.get(), nullptr, nullptr));
    if (!socket || !is_current_user(socket.get())) return;
    prepare(socket.get());
    clients_.push_back({++last_number_, std::move(socket), {}, {}});
  }

  void read_from(Client& c) {
    char chunk[kChunk];
    const ssize_t n = read(c.socket.get(), chunk, sizeof chunk);
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
    if (n <= 0) {
      c.gone = true;
      return;
    }
    const size_t searched = c.in.size();
    c.in.append(chunk, static_cast<size_t>(n));
    size_t start = 0;
    for (size_t end = c.in.find('\n', searched); end != std::string::npos; end = c.in.find('\n', start)) {
      std::string line = c.in.substr(start, end - start);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (!line.empty()) on_line_(c.number, std::move(line));
      start = end + 1;
    }
    c.in.erase(0, start);
    if (c.in.size() > kMaxLine) c.gone = true;
  }

  void write_to(Client& c) {
    while (c.sent < c.out.size()) {
#ifdef MSG_NOSIGNAL
      const ssize_t n = ::send(c.socket.get(), c.out.data() + c.sent, c.out.size() - c.sent, MSG_NOSIGNAL);
#else
      const ssize_t n = write(c.socket.get(), c.out.data() + c.sent, c.out.size() - c.sent);
#endif
      if (n < 0 && errno == EINTR) continue;
      if (n < 0 && errno == EAGAIN) return;
      if (n <= 0) {
        c.gone = true;
        return;
      }
      c.sent += static_cast<size_t>(n);
    }
    c.out.clear();
    c.sent = 0;
  }

  const OnLine on_line_;
  std::string path_;
  Descriptor listener_, wake_read_, wake_write_;
  std::atomic<bool> ending_{false};
  std::thread thread_;
  std::vector<Client> clients_;
  uint64_t last_number_ = 0;

  std::mutex mutex_;
  std::deque<Message> outbox_;
};

}  // namespace

std::unique_ptr<LineServer> LineServer::start(const std::string& app_id, OnLine on_line, std::string& error) {
  auto server = std::make_unique<SocketServer>(std::move(on_line));
  return server->open(app_id, error) ? std::move(server) : nullptr;
}

}  // namespace dia
