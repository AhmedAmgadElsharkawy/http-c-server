# http-c-server

A minimal HTTP/1.1 server written in C from scratch using POSIX sockets, built to uncover the abstractions and under-the-hood work that web frameworks hide.

## Table of Contents

- [Architecture](#architecture)
- [Prerequisites](#prerequisites)
- [Installation](#installation)
- [API Endpoints & Ports](#api-endpoints--ports)
- [Features](#features)
- [Tech Stack](#tech-stack)

## Architecture

A single-threaded, iterative TCP server: it creates a listening IPv4 socket on the port passed as a command-line argument, accepts one client connection at a time, reads and parses the full HTTP request, sends the response, and closes the connection before handling the next client.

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

## API Endpoints & Ports

### Ports

| Service | Address |
|---|---|
| HTTP server | `http://localhost:<port>` (port supplied as `argv[1]`, binds to all IPv4 interfaces) |

### HTTP Responses

| Method & Route | Status | Description |
|---|---|---|
| `GET /` | `200 OK` | Returns `<html><body><h1>HI!</h1></body></html>` (`Content-Type: text/html`) |
| Any method, path != `/` | `404 Not Found` | Path does not exist (includes `Allow: GET`) |
| Non-`GET` on `/` | `405 Method Not Allowed` | Only `GET` is allowed |
| Malformed / invalid request | `400 Bad Request` | Bad request line, unsupported HTTP version, malformed headers, or `Transfer-Encoding` |
| No data within 10 seconds | `408 Request Timeout` | Timed out waiting for the request |
| Receive / buffer overflow error | `500 Internal Server Error` | Failed to read the request |

All responses include `Connection: close` — persistent connections are not supported, and `Content-Length` is sent for every response.

## Features

- **Raw POSIX socket lifecycle** — `getaddrinfo` with `AI_PASSIVE`, `SO_REUSEADDR`, `listen` with a backlog of 20, `SIGPIPE` ignored, and sequential `accept`/`close` handling.
- **Incremental HTTP/1.1 request reading** — reads until the `\r\n\r\n` header terminator, correctly handling the delimiter split across multiple `recv` calls, then reads any remaining body specified by `Content-Length`.
- **Request parsing into `ParsedReq`** — method, path, version, headers, content length, and body.
- **Timeout protection** — `select` with a 10-second timeout on receive operations to avoid blocking forever on stalled clients.
- **Basic request validation** — enforces HTTP/1.1, rejects duplicate `Content-Length` or `Transfer-Encoding` headers, rejects both `Content-Length` and `Transfer-Encoding` together, rejects unsupported `Transfer-Encoding`, and parses numeric `Content-Length` values with overflow detection.
- **Guaranteed full sends** — `send_all` loops until every byte of the response is transmitted.
- **10,000-byte request buffer** with overflow handling.

## Tech Stack

- **Language:** C
- **Networking:** POSIX sockets (`getaddrinfo`, `bind`, `listen`, `accept`, `recv`, `send`), `select`
- **Build:** GNU Make, GCC (`-MMD -MP` dependency generation)
- **Documentation:** Doxygen
- **License:** MIT (see `LICENSE`)
