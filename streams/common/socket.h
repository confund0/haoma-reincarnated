#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <sys/types.h>

namespace haoma::streams {

int listen_local(uint16_t port);

int listen_local_unix(const std::string& name);

int accept_one(int listen_fd);

int accept_same_uid(std::atomic<int>& listen_fd, uid_t want);

}
