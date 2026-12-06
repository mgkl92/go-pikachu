// Blocking TCP sockets shared by the listener and the mail relay client.
//
// The handle is intptr_t so the platform socket type stays out of headers;
// kInvalidSocket is -1, which matches POSIX and the Winsock INVALID_SOCKET
// value once cast.
#ifndef MGKL_PKQGO_NET_TCP_H_
#define MGKL_PKQGO_NET_TCP_H_

#include <cstddef>
#include <cstdint>
#include <string>

namespace mgkl::tcp {

using Socket = intptr_t;
inline constexpr Socket kInvalidSocket = -1;

// Creates, binds, and listens on `port`. `bind_addr` is an IPv4 literal;
// "0.0.0.0" or an empty string listens on every interface.
Socket Listen(
    uint16_t port,
    const std::string& bind_addr,
    std::string* err
);

// Accepts one connection and fills `peer` with "ip:port". Returns
// kInvalidSocket when no connection was accepted.
Socket Accept(
    Socket listen_fd,
    std::string* peer
);

// Resolves `host` and connects. `host` may be a name or an IPv4 literal.
Socket Connect(
    const std::string& host,
    uint16_t port,
    std::string* err
);

void Close(
    Socket fd
);
void Shutdown(
    Socket fd
);

int SendRaw(
    Socket fd,
    const uint8_t* data,
    size_t size
);
int RecvRaw(
    Socket fd,
    uint8_t* data,
    size_t size
);
bool IsRecvTimeout();

bool SetRecvTimeout(
    Socket fd,
    int milliseconds
);
bool SetSendTimeout(
    Socket fd,
    int milliseconds
);
bool SendAll(
    Socket fd,
    const uint8_t* data,
    size_t size
);

}  // namespace mgkl::tcp

#endif  // MGKL_PKQGO_NET_TCP_H_
