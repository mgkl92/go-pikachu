#include "net/tcp.h"

#include <cerrno>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace mgkl::tcp {
namespace {

#ifdef _WIN32
using native_socket = SOCKET;
constexpr native_socket kNativeInvalid = INVALID_SOCKET;
#else
using native_socket = int;
constexpr native_socket kNativeInvalid = -1;
#endif

native_socket ToNative(
    Socket fd
) {
  return static_cast<native_socket>(fd);
}

}  // namespace

Socket Listen(
    uint16_t port,
    const std::string& bind_addr,
    std::string* err
) {
  const native_socket fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (fd == kNativeInvalid) {
    *err = "socket() failed";
    return kInvalidSocket;
  }
  int reuse = 1;
  ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

  sockaddr_in address{};
  address.sin_family = AF_INET;
  if (bind_addr.empty() || bind_addr == "0.0.0.0") {
    address.sin_addr.s_addr = htonl(INADDR_ANY);
  } else if (inet_pton(AF_INET, bind_addr.c_str(), &address.sin_addr) != 1) {
    *err = "invalid bind address " + bind_addr;
    Close(static_cast<Socket>(fd));
    return kInvalidSocket;
  }
  address.sin_port = htons(port);
  if (::bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
    *err = "bind() failed: port " + std::to_string(port) + " is taken";
    Close(static_cast<Socket>(fd));
    return kInvalidSocket;
  }
  if (::listen(fd, 64) != 0) {
    *err = "listen() failed";
    Close(static_cast<Socket>(fd));
    return kInvalidSocket;
  }
  return static_cast<Socket>(fd);
}

Socket Accept(
    Socket listen_fd,
    std::string* peer
) {
  sockaddr_in address{};
#ifdef _WIN32
  int length = sizeof(address);
#else
  socklen_t length = sizeof(address);
#endif
  const native_socket fd = ::accept(
      ToNative(listen_fd), reinterpret_cast<sockaddr*>(&address), &length
  );
  if (fd == kNativeInvalid) return kInvalidSocket;

  char text[INET_ADDRSTRLEN] = {};
  inet_ntop(AF_INET, &address.sin_addr, text, sizeof(text));
  *peer = std::string(text) + ":" + std::to_string(ntohs(address.sin_port));
  return static_cast<Socket>(fd);
}

Socket Connect(
    const std::string& host,
    uint16_t port,
    std::string* err
) {
  addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* result = nullptr;
  const std::string port_text = std::to_string(port);
  if (getaddrinfo(host.c_str(), port_text.c_str(), &hints, &result) != 0) {
    *err = "cannot resolve " + host;
    return kInvalidSocket;
  }

  Socket connected = kInvalidSocket;
  for (addrinfo* entry = result; entry != nullptr; entry = entry->ai_next) {
    const native_socket fd = ::socket(entry->ai_family, entry->ai_socktype, entry->ai_protocol);
    if (fd == kNativeInvalid) continue;
    if (::connect(fd, entry->ai_addr, static_cast<int>(entry->ai_addrlen)) == 0) {
      connected = static_cast<Socket>(fd);
      break;
    }
    Close(static_cast<Socket>(fd));
  }
  freeaddrinfo(result);

  if (connected == kInvalidSocket) *err = "cannot connect to " + host + ":" + port_text;
  return connected;
}

void Close(
    Socket fd
) {
#ifdef _WIN32
  closesocket(ToNative(fd));
#else
  close(ToNative(fd));
#endif
}

void Shutdown(
    Socket fd
) {
#ifdef _WIN32
  ::shutdown(ToNative(fd), SD_BOTH);
#else
  ::shutdown(ToNative(fd), SHUT_RDWR);
#endif
}

int SendRaw(
    Socket fd,
    const uint8_t* data,
    size_t size
) {
#ifdef _WIN32
  return ::send(ToNative(fd), reinterpret_cast<const char*>(data), static_cast<int>(size), 0);
#else
  return static_cast<int>(::send(ToNative(fd), data, size, 0));
#endif
}

int RecvRaw(
    Socket fd,
    uint8_t* data,
    size_t size
) {
#ifdef _WIN32
  return ::recv(ToNative(fd), reinterpret_cast<char*>(data), static_cast<int>(size), 0);
#else
  return static_cast<int>(::recv(ToNative(fd), data, size, 0));
#endif
}

bool IsRecvTimeout() {
#ifdef _WIN32
  const int error = WSAGetLastError();
  return error == WSAETIMEDOUT || error == WSAEWOULDBLOCK;
#else
  return errno == EAGAIN || errno == EWOULDBLOCK;
#endif
}

bool SetRecvTimeout(
    Socket fd,
    int milliseconds
) {
#ifdef _WIN32
  const DWORD timeout = static_cast<DWORD>(milliseconds);
  return ::setsockopt(
             ToNative(fd),
             SOL_SOCKET,
             SO_RCVTIMEO,
             reinterpret_cast<const char*>(&timeout),
             sizeof(timeout)
         ) == 0;
#else
  timeval timeout{};
  timeout.tv_sec = milliseconds / 1000;
  timeout.tv_usec = (milliseconds % 1000) * 1000;
  return ::setsockopt(ToNative(fd), SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0;
#endif
}

bool SetSendTimeout(
    Socket fd,
    int milliseconds
) {
#ifdef _WIN32
  const DWORD timeout = static_cast<DWORD>(milliseconds);
  return ::setsockopt(
             ToNative(fd),
             SOL_SOCKET,
             SO_SNDTIMEO,
             reinterpret_cast<const char*>(&timeout),
             sizeof(timeout)
         ) == 0;
#else
  timeval timeout{};
  timeout.tv_sec = milliseconds / 1000;
  timeout.tv_usec = (milliseconds % 1000) * 1000;
  return ::setsockopt(ToNative(fd), SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) == 0;
#endif
}

bool SendAll(
    Socket fd,
    const uint8_t* data,
    size_t size
) {
  size_t sent = 0;
  while (sent < size) {
    const int written = SendRaw(fd, data + sent, size - sent);
    if (written <= 0) return false;
    sent += static_cast<size_t>(written);
  }
  return true;
}

}  // namespace mgkl::tcp
