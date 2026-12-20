# Iris

**A modern, exception-free C++23 RAII wrapper for POSIX sockets.**

Iris is a single-header library that turns raw Berkeley/POSIX socket calls into a clean, move-only RAII type with `std::expected`-based error handling. No exceptions, no leaks, no boilerplate — just straightforward networking code.

```cpp
#include "iris.hpp"

iris::socket sock;
if (auto r = sock.connect(iris::SocketType::TCP, "localhost", 8080); !r)
  return 1;

(void)sock.send_all("ping");
auto response = sock.recv();
```

---

## Features

- **Header-only** — drop in `iris.hpp`, nothing else to build or link.
- **RAII resource management** — the socket descriptor is closed automatically on destruction; move semantics transfer ownership safely.
- **Exception-free** — every fallible operation returns `std::expected<T, std::string_view>` instead of throwing.
- **C++23 & concepts** — built on `std::expected`, `std::to_underlying`, and a `Buffer` concept that accepts any contiguous container or view.
- **TCP and UDP** — create, bind, listen, connect, accept, send, and receive over either transport.
- **Hostname resolution** — `connect()` accepts both dotted-quad addresses (`"127.0.0.1"`) and hostnames (`"localhost"`).
- **Complete-send guarantee** — `send_all()` loops over partial writes so the entire payload is transmitted.
- **Rapid-restart friendly** — `SO_REUSEADDR` is enabled automatically when binding.

## Requirements

| | |
|---|---|
| Language | C++23 |
| Platform | POSIX (Linux, macOS, BSD) |
| Dependencies | None (standard library + POSIX sockets only) |

## Installation

Copy `iris.hpp` into your project and include it:

```cpp
#include "iris.hpp"
```

Or compile with your include path directly:

```bash
g++ -std=c++23 -Wall -Wextra -I/path/to/iris main.cpp
```

## Quick start

### Server

```cpp
#include "iris.hpp"

int main()
{
  iris::socket server;
  if (auto r = server.listen(iris::SocketType::TCP, 8080); !r)
    return 1;

  auto client = server.accept();
  if (!client)
    return 1;

  auto request = client->recv();
  if (!request)
    return 1;

  (void)client->send_all("Hello from Iris!");
  return 0;
}
```

### Client

```cpp
#include "iris.hpp"

int main()
{
  iris::socket sock;
  if (auto r = sock.connect(iris::SocketType::TCP, "localhost", 8080); !r)
    return 1;

  (void)sock.send_all("ping");

  if (auto response = sock.recv(); response)
    return 0;

  return 1;
}
```

## API reference

### `iris::SocketType`

| Value | Description |
|---|---|
| `TCP` | Connection-oriented, reliable byte stream (`SOCK_STREAM`) |
| `UDP` | Connectionless, unreliable datagrams (`SOCK_DGRAM`) |

### `iris::Buffer`

A concept satisfied by any contiguous memory region exposing `size()` and `data()` — `std::string`, `std::string_view`, `std::vector`, `std::array`, `std::span`, and similar types.

### `iris::socket`

| Member | Signature (simplified) | Description |
|---|---|---|
| `socket()` | `socket() noexcept` | Constructs a closed socket. |
| `is_open()` | `bool is_open() const noexcept` | `true` if the descriptor is valid. |
| `native_handle()` | `int native_handle() const noexcept` | Returns the raw file descriptor, or `-1`. |
| `close()` | `std::expected<void, std::string_view>` | Closes the descriptor. |
| `listen()` | `std::expected<void, std::string_view> listen(SocketType, uint16_t port)` | Creates, binds, and (for TCP) listens on `INADDR_ANY`. |
| `connect()` | `std::expected<void, std::string_view> connect(SocketType, std::string_view host, uint16_t port)` | Resolves `host` and connects to it. |
| `accept()` | `std::expected<socket, std::string_view> accept()` | Blocks until a TCP client connects; returns a new owning socket. |
| `recv()` | `std::expected<std::string, std::string_view> recv(size_t max_bytes = 4096)` | Receives up to `max_bytes`; an empty string signals peer disconnect. |
| `send()` | `std::expected<size_t, std::string_view> send(const Buffer auto&)` | Sends the buffer once; returns bytes transmitted (may be partial). |
| `send_all()` | `std::expected<void, std::string_view> send_all(const Buffer auto&)` | Sends the entire buffer, retrying on partial writes. |

Both `send` and `send_all` provide `std::string_view` overloads for string literals and views.

`iris::socket` is **move-only**: copying is deleted, moving transfers ownership, and the source is left closed.

## Error handling

Iris never throws. Failures are reported as `std::unexpected` with a human-readable description:

```cpp
iris::socket sock;

if (auto r = sock.connect(iris::SocketType::TCP, "example.com", 443); !r)
  std::fprintf(stderr, "connect failed: %.*s\n",
               static_cast<int>(r.error().size()), r.error().data());
```

## Design notes

- **IPv4 only** — sockets are created with `AF_INET`.
- **`listen()` reuses the socket** — if the socket is already open, it is closed before rebinding.
- **`connect()` closes first** — calling `connect` on an open socket closes the existing descriptor before establishing the new connection.
- **Destructors are `noexcept`** — cleanup never propagates errors; call `close()` explicitly if you need to observe failures.

## License

MIT
