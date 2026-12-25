# http-c-server

A HTTP/1.1 server written in C from scratch using POSIX sockets, built to uncover the abstractions and under-the-hood work that web frameworks hide.

## Table of Contents

- [Architecture](#architecture)
- [Prerequisites](#prerequisites)
- [Installation](#installation)
- [Features](#features)
- [Tech Stack](#tech-stack)

## Architecture

A single-threaded, iterative TCP server: it creates a listening IPv4 socket on the port passed as a command-line argument, accepts one client connection at a time, reads and parses the full HTTP request, sends the response, and closes the connection.

| File | Responsibility |
|---|---|
| `src/main.c` | Socket setup (`getaddrinfo`, `socket`, `setsockopt`, `bind`, `listen`), accept loop, and response selection |
| `src/network_io.c` | `recv_all` (timeout-guarded header/body reading and request parsing) and `send_all` (complete response sending) |
| `src/utils.c` | `parse_lnum` — strict string-to-long parsing with invalid-character and overflow checks |
| `include/*.h` | Public interfaces and the `ParsedReq` struct |
| `Makefile` | Builds `build/http_c_server` with header dependency tracking |

API documentation is generated with Doxygen (config in `doxygen.txt`):

```bash
make docs
python3 -m http.server 8000 --directory docs/doxygen/html
```

Then open `http://localhost:8000`. The GitHub Actions workflow also generates the HTML on every push and uploads it as a downloadable `doxygen-html` artifact.

## Prerequisites

- **GCC** (C compiler)
- **GNU Make**
- **Linux / POSIX environment** — uses `select`, `strtok_r`, and the GNU `memmem` extension
- **curl** (or any HTTP client) for testing

No third-party libraries are required.

## Installation

1. **Clone the repository:**

   ```bash
   git clone https://github.com/AhmedAmgadElsharkawy/http-c-server.git
   cd http-c-server
   ```

2. **Build with Make:**

   ```bash
   make
   ```

   This produces `build/http_c_server`. Run `make clean` to remove the `build` directory.

3. **Start the server on a port of your choice:**

   ```bash
   ./build/http_c_server 8080
   ```

   The server binds to all interfaces (`0.0.0.0`) on the given port and prints `server is listening to port: 8080.....`.

4. **Test it:**

   ```bash
   curl -i http://localhost:8080/          # 200 OK
   curl -i http://localhost:8080/other     # 404 Not Found
   curl -i -X POST http://localhost:8080/  # 405 Method Not Allowed
   ```

## Features

- **Solved partial POSIX socket buffer message reads and writes**
  - `recv_all` wraps POSIX `recv()` to read incrementally, guided by the double CRLF (`\r\n\r\n`) header terminator and `Content-Length` to solve TCP's byte-stream fragmentation.
  - `send_all` wraps POSIX `send()` in a write loop to guarantee complete response delivery.

- **Receive timeout protection** to avoid blocking forever on stalled clients.

- **Basic request validation** to reject malformed HTTP requests.

## Tech Stack

- **Language:** C
- **Networking:** POSIX sockets
- **Build:** GNU Make, GCC
- **Documentation:** Doxygen

