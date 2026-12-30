#include "pipe_server.h"

#include <sddl.h>

#include <algorithm>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace dia::win {

namespace {

constexpr size_t kMaxLine = 16u << 20;
constexpr size_t kMaxClients = 16;
constexpr DWORD kChunk = 64 * 1024;

// "Full access for the current user, nothing for anybody else."
class OnlyMe {
 public:
  OnlyMe() {
    HANDLE raw = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw)) return;
    const Handle token(raw);
    alignas(TOKEN_USER) BYTE user[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    DWORD size = 0;
    LPWSTR sid = nullptr;
    if (!GetTokenInformation(token.get(), TokenUser, user, sizeof user, &size)) return;
    if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(user)->User.Sid, &sid)) return;
    const std::wstring rules = std::wstring(L"D:P(A;;GA;;;") + sid + L")";
    LocalFree(sid);
    ConvertStringSecurityDescriptorToSecurityDescriptorW(rules.c_str(), SDDL_REVISION_1, &attributes_.lpSecurityDescriptor, nullptr);
  }
  ~OnlyMe() { LocalFree(attributes_.lpSecurityDescriptor); }
  OnlyMe(const OnlyMe&) = delete;
  OnlyMe& operator=(const OnlyMe&) = delete;

  SECURITY_ATTRIBUTES* get() { return attributes_.lpSecurityDescriptor ? &attributes_ : nullptr; }

 private:
  SECURITY_ATTRIBUTES attributes_{sizeof(SECURITY_ATTRIBUTES), nullptr, FALSE};
};

}  // namespace

// Everything below runs on the server's thread, unless it says otherwise. Reads and writes complete in calls to their
// "completion routines", which Windows makes while the thread waits.
class PipeServer::Worker {
 public:
  Worker(std::wstring name, OnLine on_line) : name_(std::move(name)), on_line_(std::move(on_line)) {
    for (Handle* e : {&stop_, &wake_, &connected_}) *e = Handle(CreateEventW(nullptr, FALSE, FALSE, nullptr));
  }

  // Before the thread runs, so that the caller hears about problems.
  bool open_first() { return security_.get() && listen(); }

  void start() {
    thread_ = std::thread([this] { run(); });
  }

  void stop() {  // caller's thread
    SetEvent(stop_.get());
    if (thread_.joinable()) thread_.join();
  }

  void send(uint64_t client, std::string line) {  // any thread
    {
      std::lock_guard lock(mutex_);
      outbox_.push_back({client, std::move(line)});
    }
    SetEvent(wake_.get());
  }

 private:
  struct Client {
    Worker* worker;
    uint64_t number;
    Handle pipe;
    OVERLAPPED reading{}, writing{};
    bool is_reading = false, is_writing = false, closed = false;
    std::vector<char> chunk;
    std::string input;
    std::deque<std::string> output;
  };

  // Creates the end of the pipe that the next client will get.
  bool listen() {
    // The first one must really be the first, or somebody else has the name already.
    const DWORD first = std::exchange(is_first_, false) ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0;
    next_ = Handle(CreateNamedPipeW(name_.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | first,
                                    PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                    PIPE_UNLIMITED_INSTANCES, kChunk, kChunk, 0, security_.get()));
    if (!next_) return false;
    connecting_ = {};
    connecting_.hEvent = connected_.get();
    // Somebody may be there already, or even gone again. Then reading will tell.
    if (!ConnectNamedPipe(next_.get(), &connecting_) && GetLastError() != ERROR_IO_PENDING) SetEvent(connected_.get());
    return true;
  }

  void run() {
    const HANDLE events[] = {stop_.get(), wake_.get(), connected_.get()};
    for (;;) {
      switch (WaitForMultipleObjectsEx(3, events, FALSE, INFINITE, TRUE)) {
        case WAIT_OBJECT_0: return finish();
        case WAIT_OBJECT_0 + 1: deliver(); break;
        case WAIT_OBJECT_0 + 2: accept(); break;
        default: break;  // a read or a write is done, and its routine has run
      }
      remove_closed();
      if (!next_ && clients_.size() < kMaxClients) listen();
    }
  }

  void accept() {
    auto client = std::make_unique<Client>();
    client->worker = this;
    client->number = ++last_number_;
    client->pipe = std::move(next_);
    client->chunk.resize(kChunk);
    clients_.push_back(std::move(client));
    read(*clients_.back());
  }

  void read(Client& c) {
    c.reading = {};
    c.reading.hEvent = &c;  // free for our use with completion routines
    c.is_reading = ReadFileEx(c.pipe.get(), c.chunk.data(), kChunk, &c.reading, [](DWORD error, DWORD bytes, OVERLAPPED* o) {
                     Client& client = *static_cast<Client*>(o->hEvent);
                     client.is_reading = false;
                     client.worker->on_read(client, error, bytes);
                   }) != 0;
    if (!c.is_reading) close(c);
  }

  void on_read(Client& c, DWORD error, DWORD bytes) {
    if (error || bytes == 0 || c.closed) return close(c);
    size_t searched = c.input.size();
    c.input.append(c.chunk.data(), bytes);
    size_t start = 0;
    for (size_t end; (end = c.input.find('\n', std::max(start, searched))) != std::string::npos; start = end + 1) {
      std::string line = c.input.substr(start, end - start);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (!line.empty()) on_line_(c.number, std::move(line));
    }
    c.input.erase(0, start);
    if (c.input.size() > kMaxLine) return close(c);
    read(c);
  }

  void deliver() {
    std::deque<Message> messages;
    {
      std::lock_guard lock(mutex_);
      messages.swap(outbox_);
    }
    for (Message& m : messages)
      for (const auto& c : clients_)
        if (c->number == m.client && !c->closed) {
          c->output.push_back(std::move(m.line) + "\n");
          write(*c);
          break;
        }
  }

  void write(Client& c) {
    if (c.is_writing || c.output.empty() || c.closed) return;
    c.writing = {};
    c.writing.hEvent = &c;
    c.is_writing = WriteFileEx(c.pipe.get(), c.output.front().data(), static_cast<DWORD>(c.output.front().size()), &c.writing,
                               [](DWORD error, DWORD, OVERLAPPED* o) {
                                 Client& client = *static_cast<Client*>(o->hEvent);
                                 client.is_writing = false;
                                 client.output.pop_front();
                                 if (error) client.worker->close(client);
                                 else client.worker->write(client);
                               }) != 0;
    if (!c.is_writing) close(c);
  }

  void close(Client& c) {
    if (std::exchange(c.closed, true)) return;
    CancelIoEx(c.pipe.get(), nullptr);  // the routines still run, that's when the memory is free
  }

  void remove_closed() {
    std::erase_if(clients_, [](const auto& c) { return c->closed && !c->is_reading && !c->is_writing; });
  }

  void finish() {
    deliver();  // the last answers
    for (int i = 0; i < 10 && std::any_of(clients_.begin(), clients_.end(), [](const auto& c) { return c->is_writing; }); ++i) SleepEx(10, TRUE);
    for (const auto& c : clients_) close(*c);
    if (next_) {
      CancelIoEx(next_.get(), &connecting_);
      DWORD ignored = 0;
      GetOverlappedResult(next_.get(), &connecting_, &ignored, TRUE);
    }
    while (remove_closed(), !clients_.empty()) SleepEx(INFINITE, TRUE);
  }

  struct Message {
    uint64_t client;
    std::string line;
  };

  const std::wstring name_;
  const OnLine on_line_;
  OnlyMe security_;
  Handle stop_, wake_, connected_;
  std::thread thread_;

  Handle next_;
  OVERLAPPED connecting_{};
  bool is_first_ = true;
  std::vector<std::unique_ptr<Client>> clients_;
  uint64_t last_number_ = 0;

  std::mutex mutex_;
  std::deque<Message> outbox_;
};

std::unique_ptr<PipeServer> PipeServer::start(const std::string& name, OnLine on_line, std::string& error) {
  auto worker = std::make_unique<Worker>(to_wide(name), std::move(on_line));
  if (!worker->open_first()) {
    error = GetLastError() == ERROR_ACCESS_DENIED ? "another view of this app has it already" : hresult_text(HRESULT_FROM_WIN32(GetLastError()));
    return nullptr;
  }
  worker->start();
  return std::unique_ptr<PipeServer>(new PipeServer(std::move(worker)));
}

PipeServer::PipeServer(std::unique_ptr<Worker> worker) : worker_(std::move(worker)) {}
PipeServer::~PipeServer() { worker_->stop(); }
void PipeServer::send(uint64_t client, std::string line) { worker_->send(client, std::move(line)); }

}  // namespace dia::win
