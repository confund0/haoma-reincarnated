
#include "../common/socket.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

using namespace haoma::streams;

static int fails = 0;
#define EXPECT(cond, msg) do {                                                  \
  if (!(cond)) { std::fprintf(stderr, "FAIL: %s\n", msg); fails++; }            \
} while (0)

namespace {

std::string Name(const char* what) {
  return std::string("haoma-raw-accept-test-") + what + "-" + std::to_string(::getpid());
}

int ConnectAbstract(const std::string& name) {
  int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  std::memcpy(addr.sun_path + 1, name.data(), name.size());
  socklen_t len = (socklen_t)(offsetof(sockaddr_un, sun_path) + 1 + name.size());
  if (::connect(fd, (sockaddr*)&addr, len) < 0) { ::close(fd); return -1; }
  return fd;
}

void Cleanup(std::atomic<int>& lfd, std::thread& th) {
  int l = lfd.exchange(-1);
  if (l >= 0) ::shutdown(l, SHUT_RDWR);
  th.join();
  if (l >= 0) ::close(l);
}

void TestSameUid() {
  const std::string name = Name("same");
  std::atomic<int> lfd{listen_local_unix(name)};
  const int l = lfd.load();
  EXPECT(l >= 0, "same uid: listen");
  int c = ConnectAbstract(name);
  EXPECT(c >= 0, "same uid: connect");
  int a = accept_same_uid(lfd, ::getuid());
  EXPECT(a >= 0, "same uid: accepted");
  EXPECT(lfd.load() == -1, "same uid: listener taken out");
  EXPECT(::fcntl(l, F_GETFD) == -1, "same uid: listener closed after the client");
  EXPECT(ConnectAbstract(name) == -1, "same uid: a second connect is refused");
  ::close(a);
  ::close(c);
}

void TestCleanupWakesAccept() {
  std::atomic<int> lfd{listen_local_unix(Name("wake"))};
  std::atomic<int> got{-2};
  std::thread th([&] { got.store(accept_same_uid(lfd, ::getuid())); });
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  Cleanup(lfd, th);
  EXPECT(got.load() == -1, "wake: cleanup's shutdown ends a blocked accept with -1");
}

void TestOtherUidRefused() {
  const std::string name = Name("other");
  std::atomic<int> lfd{listen_local_unix(name)};
  std::atomic<int> got{-2};
  std::thread th([&] { got.store(accept_same_uid(lfd, ::getuid() + 1)); });
  int c = ConnectAbstract(name);
  EXPECT(c >= 0, "other uid: connect");
  timeval tv{2, 0};  
  ::setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  char byte = 0;
  EXPECT(::read(c, &byte, 1) == 0, "other uid: client closed by the listener side");
  EXPECT(got.load() == -2, "other uid: accept goes on");
  EXPECT(lfd.load() >= 0, "other uid: listener kept");
  Cleanup(lfd, th);
  EXPECT(got.load() == -1, "other uid: no client returned");
  ::close(c);
}

}  

int main() {
  ::alarm(10);
  TestSameUid();
  TestCleanupWakesAccept();
  TestOtherUidRefused();
  if (fails) {
    std::fprintf(stderr, "raw_accept_test: %d failure(s)\n", fails);
    return 1;
  }
  std::printf("raw_accept_test: OK\n");
  return 0;
}
