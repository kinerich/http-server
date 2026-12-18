/*
 * http-server - tiny HTTP/1.1 static file server (C, POSIX sockets)
 *
 * Forks a child per connection. Serves files from the current directory.
 * Supports GET only, one request per connection, Content-Type by extension.
 *
 * Build: make
 * Run:   ./http-server [port]   (default 8080)
 * Test:  curl http://localhost:8080/index.html
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define REQ_BUF   8192
#define FILE_BUF  8192
#define MAX_PATH  1024

static const char *content_type(const char *path) {
    const char *dot = strrchr(path, '.');
    if (!dot) return "application/octet-stream";
    if (!strcmp(dot, ".html") || !strcmp(dot, ".htm")) return "text/html";
    if (!strcmp(dot, ".css"))  return "text/css";
    if (!strcmp(dot, ".js"))   return "application/javascript";
    if (!strcmp(dot, ".json")) return "application/json";
    if (!strcmp(dot, ".png"))  return "image/png";
    if (!strcmp(dot, ".jpg") || !strcmp(dot, ".jpeg")) return "image/jpeg";
    if (!strcmp(dot, ".gif"))  return "image/gif";
    if (!strcmp(dot, ".svg"))  return "image/svg+xml";
    if (!strcmp(dot, ".txt"))  return "text/plain";
    if (!strcmp(dot, ".ico"))  return "image/x-icon";
    if (!strcmp(dot, ".pdf"))  return "application/pdf";
    return "application/octet-stream";
}

static void send_all(int fd, const char *buf, size_t len) {
    while (len > 0) {
        ssize_t n = write(fd, buf, len);
        if (n <= 0) return;
        buf += n;
        len -= (size_t)n;
    }
}

static void send_response(int fd, int code, const char *reason,
                          const char *ctype, const char *body, size_t blen) {
    char hdr[512];
    int n = snprintf(hdr, sizeof hdr,
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n"
        "\r\n", code, reason, ctype, blen);
    send_all(fd, hdr, (size_t)n);
    if (blen) send_all(fd, body, blen);
}

static void serve_file(int fd, const char *path) {
    /* sanitize: no traversal; URL path is relative to ./ */
    if (strstr(path, "..")) {
        send_response(fd, 403, "Forbidden", "text/plain", "403 Forbidden\n", 13);
        return;
    }
    const char *rel = (path[0] == '/') ? path + 1 : path;
    if (!*rel) rel = "index.html";
    if (strlen(rel) > 1000) {
        const char *b = "414 URI Too Long\n";
        send_response(fd, 414, "URI Too Long", "text/plain", b, strlen(b));
        return;
    }

    char full[MAX_PATH];
    snprintf(full, sizeof full, "./%s", rel);
    size_t flen = strlen(full);
    if (flen && full[flen - 1] == '/')
        strncat(full, "index.html", sizeof full - flen - 1);

    struct stat st;
    if (stat(full, &st) != 0 || !S_ISREG(st.st_mode)) {
        const char *b = "404 Not Found\n";
        send_response(fd, 404, "Not Found", "text/plain", b, strlen(b));
        return;
    }

    int f = open(full, O_RDONLY);
    if (f < 0) {
        const char *b = "403 Forbidden\n";
        send_response(fd, 403, "Forbidden", "text/plain", b, strlen(b));
        return;
    }

    char hdr[512];
    int n = snprintf(hdr, sizeof hdr,
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %lld\r\n"
        "Connection: close\r\n"
        "\r\n", content_type(full), (long long)st.st_size);
    send_all(fd, hdr, (size_t)n);

    char buf[FILE_BUF];
    ssize_t r;
    while ((r = read(f, buf, sizeof buf)) > 0)
        send_all(fd, buf, (size_t)r);
    close(f);
}

static void handle_client(int fd) {
    char req[REQ_BUF];
    ssize_t n = read(fd, req, sizeof req - 1);
    if (n <= 0) { close(fd); return; }
    req[n] = '\0';

    /* parse "GET /path HTTP/1.x" */
    char method[8] = {0}, path[MAX_PATH] = "/";
    if (sscanf(req, "%7s %1023s", method, path) != 2 ||
        strcmp(method, "GET") != 0) {
        const char *b = "400 Bad Request\n";
        send_response(fd, 400, "Bad Request", "text/plain", b, strlen(b));
        close(fd);
        return;
    }
    /* strip query string */
    char *q = strchr(path, '?');
    if (q) *q = '\0';

    serve_file(fd, path);
    close(fd);
}

int main(int argc, char **argv) {
    int port = argc > 1 ? atoi(argv[1]) : 8080;
    if (port <= 0 || port > 65535) {
        fprintf(stderr, "usage: %s [port]\n", argv[0]);
        return 1;
    }

    signal(SIGCHLD, SIG_IGN);           /* auto-reap children */
    signal(SIGPIPE, SIG_IGN);

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) { perror("socket"); return 1; }

    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof opt);

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port   = htons((uint16_t)port),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(srv, (struct sockaddr *)&addr, sizeof addr) != 0) {
        perror("bind"); return 1;
    }
    if (listen(srv, 64) != 0) { perror("listen"); return 1; }

    printf("http-server listening on :%d (serving ./)\n", port);
    fflush(stdout);

    for (;;) {
        int c = accept(srv, NULL, NULL);
        if (c < 0) {
            if (errno == EINTR) continue;
            perror("accept");
            break;
        }
        pid_t pid = fork();
        if (pid == 0) {
            close(srv);
            handle_client(c);
            _exit(0);
        }
        close(c);
        if (pid < 0) perror("fork");
    }
    close(srv);
    return 0;
}
