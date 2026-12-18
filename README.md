# http-server

A tiny HTTP/1.1 static file server written in C with POSIX sockets.

## Features

- Fork-per-connection concurrency model
- Serves static files from the current working directory
- Content-Type detection by file extension (html, css, js, images, json, ...)
- Path traversal protection (`..` and absolute paths rejected)
- `index.html` resolution for directory requests
- Proper `Content-Length` responses, `Connection: close`

## Build & run

```sh
make
./http-server 8080
```

Then open http://localhost:8080/ in a browser or:

```sh
curl -i http://localhost:8080/index.html
```

## How it works

1. `socket()` + `bind()` + `listen()` on the given port
2. `accept()` loop; each connection is handled by a `fork()`ed child
3. The child parses the request line (`GET /path HTTP/1.1`), rejects non-GET
   methods, strips the query string, and streams the file back
4. Children exit after one request; `SIGCHLD` is ignored so zombies are
   auto-reaped

## Possible extensions

- Keep-alive / persistent connections
- `HEAD` and `Range` request support
- MIME type table driven by a config file
- `epoll`/`kqueue` instead of forking for higher concurrency
