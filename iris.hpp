/**
 * @file iris_socket.hpp
 * @brief Modern C++23 RAII POSIX socket wrapper using std::expected.
 * @version 0.2.0
 *
 * Provides a lightweight, exception-free abstraction over Berkeley/POSIX
 * sockets with move-only RAII resource management and C++20 concept constraints.
 */

#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <netdb.h>
#include <netinet/in.h>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>

namespace iris
{

/**
 * @brief Transport protocol type for socket creation.
 */
enum class SocketType : int
{
  TCP = SOCK_STREAM, ///< Connection-oriented, reliable byte stream (TCP).
  UDP = SOCK_DGRAM,  ///< Connectionless, unreliable datagrams (UDP).
};

/**
 * @brief Constrains types representing a contiguous region of memory.
 *
 * Satisfied by standard containers and views such as `std::string`,
 * `std::string_view`, `std::vector`, `std::array`, and `std::span`.
 *
 * @tparam T Candidate buffer type.
 */
template <class T>
concept Buffer = requires(const T &t) {
  { t.size() } -> std::integral;
  { t.data() } -> std::convertible_to<const void *>;
};

/**
 * @brief Move-only RAII wrapper around a POSIX file descriptor socket.
 *
 * Automatically closes the underlying socket descriptor upon destruction.
 * All fallible operations return `std::expected` rather than throwing
 * exceptions.
 */
class socket
{
public:
  /// @brief Represents an invalid or closed POSIX file descriptor.
  static constexpr int invalid_fd = -1;

private:
  int m_fd{invalid_fd};

  /**
   * @brief Constructs a socket by taking ownership of an existing descriptor.
   * @param fd Valid POSIX socket file descriptor.
   */
  explicit socket(int fd) noexcept : m_fd{fd}
  {
  }

public:
  /**
   * @brief Constructs an uninitialized (closed) socket.
   */
  socket() noexcept = default;

  /**
   * @brief Destroys the socket and closes the underlying descriptor if open.
   */
  ~socket() noexcept
  {
    (void)close();
  }

  socket(const socket &) = delete;
  socket &operator=(const socket &) = delete;

  /**
   * @brief Move-constructs a socket, transferring descriptor ownership.
   * @param other Source socket; left in a closed state (`invalid_fd`).
   */
  socket(socket &&other) noexcept : m_fd{std::exchange(other.m_fd, invalid_fd)}
  {
  }

  /**
   * @brief Move-assigns a socket, closing any currently owned descriptor first.
   * @param other Source socket; left in a closed state (`invalid_fd`).
   * @return Reference to `*this`.
   */
  socket &operator=(socket &&other) noexcept
  {
    if (this != &other)
    {
      (void)close();
      m_fd = std::exchange(other.m_fd, invalid_fd);
    }
    return *this;
  }

  /**
   * @brief Checks whether the socket holds an open file descriptor.
   * @return `true` if the descriptor is valid, `false` otherwise.
   */
  [[nodiscard]] bool is_open() const noexcept
  {
    return m_fd >= 0;
  }

  /**
   * @brief Returns the underlying POSIX file descriptor.
   * @return Native file descriptor, or `invalid_fd` (`-1`) if closed.
   */
  [[nodiscard]] int native_handle() const noexcept
  {
    return m_fd;
  }

  /**
   * @brief Closes the underlying socket file descriptor.
   * @return Empty `std::expected` on success, or an error description on failure.
   */
  std::expected<void, std::string_view> close() noexcept
  {
    if (!is_open())
      return std::unexpected("Socket not open!");

    if (::close(m_fd) < 0)
    {
      m_fd = invalid_fd;
      return std::unexpected("Failed to close socket!");
    }

    m_fd = invalid_fd;
    return {};
  }

  /**
   * @brief Creates, binds, and (for TCP) listens on an IPv4 port (`INADDR_ANY`).
   *
   * Enables `SO_REUSEADDR` automatically to avoid `EADDRINUSE` during rapid
   * restarts. If the socket is already open, it is closed prior to rebinding.
   *
   * @param type Transport protocol (`SocketType::TCP` or `SocketType::UDP`).
   * @param port Host-byte-order port number to bind to.
   * @return Empty `std::expected` on success, or an error description on failure.
   */
  [[nodiscard]] std::expected<void, std::string_view> listen(SocketType type,
                                                             uint16_t port) noexcept
  {
    if (is_open())
      (void)close();

    m_fd = ::socket(AF_INET, std::to_underlying(type), 0);
    if (!is_open())
      return std::unexpected("Failed to open socket!");

    int opt{1};
    ::setsockopt(m_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);

    if (::bind(m_fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0)
    {
      (void)close();
      return std::unexpected("Failed to bind socket!");
    }

    if (type == SocketType::TCP && ::listen(m_fd, SOMAXCONN) < 0)
    {
      (void)close();
      return std::unexpected("Failed to listen on socket!");
    }

    return {};
  }

  /**
   * @brief Connects the socket to a remote IPv4 host or domain name.
   *
   * Resolves `host` via `getaddrinfo` (supporting both dotted-quad IPv4
   * addresses like `"127.0.0.1"` and hostnames like `"localhost"`). If the
   * socket is already open, it is closed first.
   *
   * @param type Transport protocol (`SocketType::TCP` or `SocketType::UDP`).
   * @param host Target IPv4 address or hostname.
   * @param port Target host-byte-order port number.
   * @return Empty `std::expected` on success, or an error description on failure.
   */
  [[nodiscard]] std::expected<void, std::string_view> connect(SocketType type,
                                                              std::string_view host,
                                                              uint16_t port)
  {
    if (is_open())
      (void)close();

    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = std::to_underlying(type);

    const std::string host_str{host};
    const std::string port_str = std::to_string(port);

    addrinfo *results{nullptr};
    if (::getaddrinfo(host_str.c_str(), port_str.c_str(), &hints, &results) != 0)
      return std::unexpected("Failed to resolve host!");

    for (addrinfo *rp = results; rp != nullptr; rp = rp->ai_next)
    {
      int fd = ::socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
      if (fd < 0)
        continue;

      if (::connect(fd, rp->ai_addr, rp->ai_addrlen) == 0)
      {
        m_fd = fd;
        ::freeaddrinfo(results);
        return {};
      }

      ::close(fd);
    }

    ::freeaddrinfo(results);
    return std::unexpected("Failed to connect to host!");
  }

  /**
   * @brief Blocks until an incoming TCP client connection arrives.
   * @return A newly accepted RAII `iris::socket` on success, or an error message.
   */
  [[nodiscard]] std::expected<socket, std::string_view> accept() noexcept
  {
    if (!is_open())
      return std::unexpected("Socket not open!");

    int client_fd = ::accept(m_fd, nullptr, nullptr);
    if (client_fd < 0)
      return std::unexpected("Failed to accept connection!");

    return socket{client_fd};
  }

  /**
   * @brief Receives up to `max_bytes` from a connected socket.
   *
   * @param max_bytes Maximum number of bytes to read in a single call.
   * @return Received payload as a `std::string` (empty string indicates peer
   *         graceful disconnect/EOF), or an error description on failure.
   */
  [[nodiscard]] std::expected<std::string, std::string_view> recv(
      size_t max_bytes = 4096)
  {
    if (!is_open())
      return std::unexpected("Socket not open!");

    std::string buffer(max_bytes, '\0');
    ssize_t bytes = ::recv(m_fd, buffer.data(), buffer.size(), 0);

    if (bytes < 0)
      return std::unexpected("Failed to receive data!");

    buffer.resize(static_cast<size_t>(bytes));
    return buffer;
  }

  /**
   * @brief Transmits up to the full contents of a contiguous buffer in a single call.
   *
   * Note: POSIX `::send` may perform a partial write on stream sockets. Use
   * `send_all()` if the entire buffer must be transmitted.
   *
   * @tparam T Contiguous buffer type satisfying `iris::Buffer`.
   * @param data Buffer containing the bytes to send.
   * @return Number of bytes transmitted on success, or an error description.
   */
  template <Buffer T>
  [[nodiscard]] std::expected<size_t, std::string_view> send(const T &data) noexcept
  {
    if (!is_open())
      return std::unexpected("Socket not open!");

    const size_t byte_len = data.size() * sizeof(*data.data());
    ssize_t sent = ::send(m_fd, data.data(), byte_len, 0);
    if (sent < 0)
      return std::unexpected("Failed to send data!");

    return static_cast<size_t>(sent);
  }

  /**
   * @brief Convenience overload for transmitting string literals and views.
   *
   * @param sv String view referencing the payload to send.
   * @return Number of bytes transmitted on success, or an error description.
   */
  [[nodiscard]] std::expected<size_t, std::string_view> send(
      std::string_view sv) noexcept
  {
    return send<std::string_view>(sv);
  }

  /**
   * @brief Reliably transmits the entire contiguous buffer, looping on partial writes.
   *
   * @tparam T Contiguous buffer type satisfying `iris::Buffer`.
   * @param data Buffer containing the bytes to send.
   * @return Empty `std::expected` once all bytes are sent, or an error description.
   */
  template <Buffer T>
  [[nodiscard]] std::expected<void, std::string_view> send_all(const T &data) noexcept
  {
    if (!is_open())
      return std::unexpected("Socket not open!");

    const auto *ptr = reinterpret_cast<const std::byte *>(data.data());
    const size_t total_bytes = data.size() * sizeof(*data.data());
    size_t total_sent = 0;

    while (total_sent < total_bytes)
    {
      ssize_t sent = ::send(m_fd, ptr + total_sent, total_bytes - total_sent, 0);
      if (sent <= 0)
        return std::unexpected("Failed to send all data!");
      total_sent += static_cast<size_t>(sent);
    }
    return {};
  }

  /**
   * @brief Convenience overload of send_all for string literals and views.
   * @param sv String view referencing the payload to send.
   * @return Empty std::expected once all bytes are sent, or an error description.
   */
  [[nodiscard]] std::expected<void, std::string_view> send_all(std::string_view sv) noexcept
  {
    return send_all<std::string_view>(sv);
  }
};
} // namespace iris
