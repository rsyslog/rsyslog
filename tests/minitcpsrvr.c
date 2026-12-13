/* SPDX-License-Identifier: Apache-2.0 */

/* a very simplistic tcp receiver for the rsyslog testbench.
 *
 * Copyright 2016,2024 Rainer Gerhards and Adiscon GmbH.
 *
 * This file is part of the rsyslog project.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *       http://www.apache.org/licenses/LICENSE-2.0
 *       -or-
 *       see COPYING.ASL20 in the source distribution
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#include "config.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <poll.h>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#include <arpa/inet.h>
#if defined(__FreeBSD__)
    #include <netinet/in.h>
#endif

#define MAX_CONNECTIONS 32
/* Keep complete testbench records buffered per connection. The segmented DA
 * TCP spill regression deliberately uses multi-kilobyte messages so TCP
 * backpressure cannot be hidden by buffers. The historic 1 KiB buffer treated
 * a fragmented larger record as a closed connection. */
#define BUFFER_SIZE (64 * 1024)

/* OK, we use a lot of global. But after all, this is "just" a small
 * testing ... that has evolved a bit ;-)
 */
char wrkBuf[4096];
ssize_t nRead;
size_t nRcv = 0;
int nConnDrop; /* how often has the connection already been dropped? */
int abortListener = 0; /* act like listener was totally aborted */
int sleepAfterConnDrop = 0; /* number of seconds to sleep() when a connection was dropped */
int dropConnection_NbrRcv = 0;
int dropConnection_MaxTimes = 0;
int opt;
int sleepStartup = 0;
int useReusePort = 0;
int exclusiveOffline = 0;
int receiveBufferSize = 0;
char *targetIP = NULL;
int targetPort = -1;
char *portFileName = NULL;
char *waitListenFileName = NULL;
char *waitReadFileName = NULL;
char *keepRunningFileName = NULL;
char *listenReadyFileName = NULL;
char *acceptReadyFileName = NULL;
char *fixedResponse = NULL;
size_t totalWritten = 0;
int listen_fd, conn_fd, fd, file_fd, nfds, port = 8080;
struct sockaddr_in server_addr;
struct pollfd fds[MAX_CONNECTIONS + 1];  // +1 for the listen socket
char buffer[MAX_CONNECTIONS + 1][BUFFER_SIZE];
int buffer_offs[MAX_CONNECTIONS + 1];

static void errout(char *reason) {
    perror(reason);
    fprintf(stderr, "minitcpsrv ABORTS!!!\n\n\n");
    exit(1);
}

static void usage(void) {
    fprintf(stderr,
            "usage: minitcpsrv [-E] [-R] [-b receiveBufferBytes] [-r response] [-w listenFile] [-L listenReadyFile] "
            "[-A acceptReadyFile] "
            "[-Q readReleaseFile] [-K keepRunningFile] -t ip-addr -p port -P portFile -f outfile\n"
            "-E reserves an exclusive offline port; requires -w and cannot be combined with -R\n");
    exit(1);
}

static void sendFixedResponse(int fd) {
    const char *response;
    size_t len;

    if (fixedResponse == NULL) return;

    response = fixedResponse;
    len = strlen(fixedResponse);
    while (len > 0) {
        const ssize_t nSent = send(fd, response, len, 0);
        if (nSent <= 0) {
            errout("send fixed response");
        }
        response += nSent;
        len -= (size_t)nSent;
    }
}

static void writeListenReadyMarker(void) {
    FILE *fp;
    int ret;

    if (listenReadyFileName == NULL) return;
    if ((fp = fopen(listenReadyFileName, "w")) == NULL) {
        errout(listenReadyFileName);
    }
    ret = fprintf(fp, "listening\n");
    if (fclose(fp) != 0 || ret < 0) {
        errout(listenReadyFileName);
    }
}

static void writeAcceptReadyMarker(void) {
    FILE *fp;
    int ret;

    if (acceptReadyFileName == NULL) return;
    if ((fp = fopen(acceptReadyFileName, "w")) == NULL) {
        errout(acceptReadyFileName);
    }
    ret = fprintf(fp, "accepted\n");
    if (fclose(fp) != 0 || ret < 0) {
        errout(acceptReadyFileName);
    }
}

static void writePortFileMarker(void) {
    FILE *fp;

    if (portFileName == NULL) return;
    if ((fp = fopen(portFileName, "w+")) == NULL) {
        errout(portFileName);
    }
    if (fprintf(fp, "%d", targetPort) < 0) {
        errout(portFileName);
    }
    if (fclose(fp) != 0) {
        errout(portFileName);
    }
}

static void waitForListenRelease(void) {
    if (waitListenFileName == NULL) return;

    fprintf(stderr, "minitcpsrv waits for listen release file %s\n", waitListenFileName);
    while (access(waitListenFileName, F_OK) != 0) {
        sleep(1);
    }
    fprintf(stderr, "minitcpsrv listen release file %s found\n", waitListenFileName);
}

/* Keep the TCP listener available while deliberately withholding reads. This
 * lets testbench clients establish connections and eventually apply normal TCP
 * backpressure without provoking connection failures or retry duplicates.
 */
static void waitForReadRelease(void) {
    if (waitReadFileName == NULL) return;

    fprintf(stderr, "minitcpsrv waits for read release file %s\n", waitReadFileName);
    while (access(waitReadFileName, F_OK) != 0) {
        usleep(10000);
    }
    fprintf(stderr, "minitcpsrv read release file %s found\n", waitReadFileName);
}

static void setReceiveBuffer(int socket_fd) {
    if (receiveBufferSize > 0 &&
        setsockopt(socket_fd, SOL_SOCKET, SO_RCVBUF, &receiveBufferSize, sizeof(receiveBufferSize)) != 0) {
        errout("setsockopt SO_RCVBUF");
    }
}

/* With -a, the listener is closed and recreated to simulate a dead server.
 * Closing an ephemeral-port listener returns its port to the kernel, and a
 * concurrently running test could get the same port for its own receiver
 * while this helper sleeps. Its sender would then deliver into the wrong
 * receiver, and both tests fail. To keep the port owned while offline, the
 * listener also sets SO_REUSEPORT, and a non-listening SO_REUSEPORT socket
 * (without SO_REUSEADDR) holds the port from just before the shutdown until
 * the new listener is bound. Connects are still refused while offline.
 * This relies on Linux SO_REUSEPORT semantics; elsewhere -a behaves as
 * before. */
static int reserveListenPort(void) {
#if defined(SO_REUSEPORT) && defined(__linux__)
    struct sockaddr_in holdAddr;
    const int one = 1;
    const int holdFd = socket(AF_INET, SOCK_STREAM, 0);

    if (holdFd < 0) {
        errout("port reservation socket");
    }
    if (setsockopt(holdFd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof(one)) < 0) {
        errout("setsockopt SO_REUSEPORT for port reservation");
    }
    memset(&holdAddr, 0, sizeof(holdAddr));
    holdAddr.sin_family = AF_INET;
    holdAddr.sin_addr.s_addr = inet_addr(targetIP);
    holdAddr.sin_port = htons(targetPort);
    if (bind(holdFd, (struct sockaddr *)&holdAddr, sizeof(holdAddr)) < 0) {
        errout("bind port reservation");
    }
    return holdFd;
#else
    return -1;
#endif
}

static void createListenSocket(void) {
    struct sockaddr_in srvAddr;
    unsigned int srvAddrLen;
    int r;

    listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        errout("Failed to create listen socket");
    }
    /* Set before listen() for TCP window negotiation, then repeat on accepted
     * sockets so the helper does not rely on platform-specific inheritance. */
    setReceiveBuffer(listen_fd);
    /* Keep restart behavior by default. Offline reservations opt out so another
     * SO_REUSEADDR listener cannot claim their bound-but-not-listening port. */
    int opt = 1;
    if (!exclusiveOffline && setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        errout("setsockopt failed for SO_REUSEADDR");
    }
    if (useReusePort) {
#ifdef SO_REUSEPORT
        if (setsockopt(listen_fd, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt)) < 0) {
            errout("setsockopt failed for SO_REUSEPORT");
        }
#else
        fprintf(stderr, "SO_REUSEPORT requested but not supported on this platform\n");
        exit(1);
#endif
    }

    fprintf(stderr, "listen on target port %d\n", targetPort);
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = inet_addr(targetIP);  // htonl(INADDR_ANY);
    server_addr.sin_port = htons(targetPort);
    srvAddrLen = sizeof(server_addr);


    int sockBound = 0;
    int try = 0;
    do {
        r = bind(listen_fd, (struct sockaddr *)&server_addr, sizeof(server_addr));
        if (r < 0) {
            if (errno == EADDRINUSE) {
                perror("minitcpsrv bind listen socket");
                if (try++ < 10) {
                    sleep(1);
                } else {
                    fprintf(stderr,
                            "minitcpsrv could not bind socket "
                            "after trying hard - terminating\n\n");
                    exit(2);
                }
            } else {
                errout("bind");
            }
        } else {
            sockBound = 1;
        }
    } while (!sockBound);

    if (getsockname(listen_fd, (struct sockaddr *)&srvAddr, &srvAddrLen) == -1) {
        errout("getsockname");
    }
    targetPort = ntohs(srvAddr.sin_port);

    /* The socket is bound but not listening while this waits. TCP connects fail
     * with connection refused, while the selected port remains reserved.
     * Publish the port before this wait so tests can configure a sender while
     * intentionally keeping the receiver offline. Normal starts publish it only
     * after listen() succeeds so port-file users do not race the listener.
     */
    if (waitListenFileName != NULL) writePortFileMarker();
    waitForListenRelease();

    if (listen(listen_fd, MAX_CONNECTIONS) < 0) {
        errout("Listen failed");
    }
    if (waitListenFileName == NULL) writePortFileMarker();
    writeListenReadyMarker();

    fds[0].fd = listen_fd;
    fds[0].events = POLLIN;
}


int main(int argc, char *argv[]) {
    int fdc;
    int fdf = -1;
    struct sockaddr_in cliAddr;
    unsigned int cliAddrLen;
    memset(fds, 0, sizeof(fds));
    memset(buffer_offs, 0, sizeof(buffer_offs));

    while ((opt = getopt(argc, argv, "aA:b:B:D:EK:L:Q:Rr:t:p:P:f:s:S:w:")) != -1) {
        switch (opt) {
            case 'a':  // abort listener: act like the server has died (shutdown and re-open listen socket)
                abortListener = 1;
                break;
            case 'A':
                acceptReadyFileName = optarg;
                break;
            case 'b': {
                char *endptr;
                errno = 0;
                const long value = strtol(optarg, &endptr, 10);
                if (errno != 0 || *endptr != '\0' || value <= 0 || value > INT_MAX) usage();
                receiveBufferSize = (int)value;
                break;
            }
            case 'E':
                exclusiveOffline = 1;
                break;
            case 'R':
                useReusePort = 1;
                break;
            case 'r':
                fixedResponse = optarg;
                break;
            case 'S':  // sleep time after connection drop
                sleepAfterConnDrop = atoi(optarg);
                break;
            case 's':  // sleep time immediately after startup
                sleepStartup = atoi(optarg);
                break;
            case 'B':  // max number of time the connection shall be dropped
                dropConnection_MaxTimes = atoi(optarg);
                break;
            case 'D':  // drop connection after this number of recv() operations (not messages)
                dropConnection_NbrRcv = atoi(optarg);
                break;
            case 'L':
                listenReadyFileName = optarg;
                break;
            case 'K':
                keepRunningFileName = optarg;
                break;
            case 'Q':
                waitReadFileName = optarg;
                break;
            case 't':
                targetIP = optarg;
                break;
            case 'p':
                targetPort = atoi(optarg);
                break;
            case 'P':
                portFileName = optarg;
                break;
            case 'f':
                if (!strcmp(optarg, "-")) {
                    fdf = 1;
                } else {
                    fprintf(stderr, "writing to file %s\n", optarg);
                    fdf = open(optarg, O_WRONLY | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR);
                    if (fdf == -1) errout(argv[3]);
                }
                break;
            case 'w':
                waitListenFileName = optarg;
                break;
            default:
                fprintf(stderr, "invalid option '%c' or value missing - terminating...\n", opt);
                usage();
                break;
        }
    }

    if (exclusiveOffline && (waitListenFileName == NULL || useReusePort)) {
        fprintf(stderr, "-E requires -w and cannot be combined with -R\n");
        usage();
    }
#if defined(SO_REUSEPORT) && defined(__linux__)
    /* -a keeps the port reserved while the listener is down, which needs
     * SO_REUSEPORT on the listener; see reserveListenPort(). */
    if (abortListener) useReusePort = 1;
#endif
    if (targetIP == NULL) {
        fprintf(stderr, "-t parameter missing -- terminating\n");
        usage();
    }
    if (targetPort == -1) {
        fprintf(stderr, "-p parameter missing -- terminating\n");
        usage();
    }
    if (fdf == -1) {
        fprintf(stderr, "-f parameter missing -- terminating\n");
        usage();
    }
    if (fixedResponse != NULL) {
        signal(SIGPIPE, SIG_IGN);
    }

    if (sleepStartup) {
        printf("minitcpsrv: deliberate sleep of %d seconds\n", sleepStartup);
        sleep(sleepStartup);
        printf("minitcpsrv: end sleep\n");
    }


    createListenSocket();
    waitForReadRelease();
    nfds = 1;

    int bKeepRunning;
    while (1) {
        /* A keep-running file turns the receiver into a durable listener for
         * tests whose clients may briefly disconnect between action batches.
         * Poll with a short timeout only in that opt-in mode so removal of the
         * file is noticed even when no sockets are active. */
        int poll_count = poll(fds, nfds, keepRunningFileName == NULL ? -1 : 100);
        if (poll_count < 0) {
            errout("poll");
        }

        bKeepRunning = keepRunningFileName != NULL && access(keepRunningFileName, F_OK) == 0;
        /* Without -K, terminate on the last connection close as before. */

        for (int i = 0; i < nfds; i++) {
            if (fds[i].revents == 0) continue;

            if (!(fds[i].revents & POLLIN)) {
                if (fds[i].fd == listen_fd) {
                    fprintf(stderr, "Error! listener revents = %d\n", fds[i].revents);
                    exit(EXIT_FAILURE);
                }
                /* POLLHUP/POLLERR is a normal end-of-stream indication for
                 * an omfwd action connection. It may accompany POLLIN, in
                 * which case the readable data below is still consumed. */
                close(fds[i].fd);
                fds[i].fd = -1;
                continue;
            }

            if (fds[i].fd == listen_fd) {
                // Accept new connection
                fprintf(stderr, "minitcpsrv: NEW CONNECT\n");
                conn_fd = accept(listen_fd, (struct sockaddr *)NULL, NULL);
                if (conn_fd < 0) {
                    perror("Accept failed");
                    continue;
                }
                if (nfds >= MAX_CONNECTIONS + 1) {
                    fprintf(stderr, "minitcpsrv connection limit reached\n");
                    close(conn_fd);
                    continue;
                }
                setReceiveBuffer(conn_fd);
                writeAcceptReadyMarker();

                fds[nfds].fd = conn_fd;
                fds[nfds].events = POLLIN;
                /* A compacted slot can retain readiness from its old socket.
                 * The new connection has not participated in poll() yet. */
                fds[nfds].revents = 0;
                buffer_offs[nfds] = 0;
                nfds++;
            } else {
                // Handle data from a client
                fd = fds[i].fd;
                const size_t bytes_to_read = sizeof(buffer[i]) - buffer_offs[i] - 1;
                int read_bytes = read(fd, &(buffer[i][buffer_offs[i]]), bytes_to_read);
                nRcv += read_bytes;
                if (read_bytes < 0) {
                    perror("Read error");
                    close(fd);
                    fds[i].fd = -1;  // Remove from poll set
                } else if (read_bytes == 0) {
                    // Connection closed
                    close(fd);
                    fds[i].fd = -1;  // Remove from poll set
                } else {
                    // last valid char in rcv buffer
                    const int last_byte = read_bytes + buffer_offs[i] - 1;
                    int last_lf = last_byte;
                    while (last_lf > -1 && buffer[i][last_lf] != '\n') {
                        --last_lf;
                    }
                    if (last_lf == -1) { /* no LF found at all */
                        buffer_offs[i] = last_byte + 1;
                    } else {
                        const int bytes_to_write = last_lf + 1;

                        const int written_bytes = write(fdf, buffer[i], bytes_to_write);
                        if (written_bytes != bytes_to_write) errout("write");
                        totalWritten += bytes_to_write;
                        sendFixedResponse(fd);
                        if (bytes_to_write == last_byte + 1) {
                            buffer_offs[i] = 0;
                        } else {
                            /* keep data in buffer, move it to start
                             * and adjust offset.
                             */
                            int unfinished_bytes = last_byte - bytes_to_write + 1;
                            memmove(buffer[i], &(buffer[i][bytes_to_write]), unfinished_bytes);
                            buffer_offs[i] = unfinished_bytes;
                        }
                    }
                }

                /* simulate connection abort, if requested */
                if ((buffer_offs[i] == 0) && (dropConnection_NbrRcv > 0) && (nRcv >= dropConnection_NbrRcv) &&
                    (dropConnection_MaxTimes > 0) && (nConnDrop < dropConnection_MaxTimes)) {
                    nConnDrop++;
                    nRcv = 0;
                    int holdFd = -1;
                    if (abortListener) {
                        fprintf(stderr, "minitcpsrv: simulating died client\n");
                        holdFd = reserveListenPort();
                        shutdown(listen_fd, SHUT_RDWR);
                    }
                    close(fd);
                    fds[i].fd = -1;  // Remove from poll set

                    if (sleepAfterConnDrop > 0) {
                        sleep(sleepAfterConnDrop);
                    }
                    if (abortListener) {
                        /* holdFd still owns the port, so the new listener
                         * gets the same port and no other test can take it.
                         */
                        close(listen_fd);
                        createListenSocket();
                        if (holdFd != -1) close(holdFd);
                        fprintf(stderr, "minitcpsrv: reactivated\n");
                    }
                    bKeepRunning = 1; /* do not abort if sole connection! */
                }
            }
        }

        // Compact the array of monitored file descriptors
        for (int i = 0; i < nfds; i++) {
            if (fds[i].fd == -1) {
                for (int j = i; j < nfds - 1; j++) {
                    fds[j] = fds[j + 1];
                    memcpy(buffer[j], buffer[j + 1], buffer_offs[j + 1]);
                    buffer_offs[j] = buffer_offs[j + 1];
                }
                i--;
                nfds--;
            }
        }
        // terminate if all connections have been closed
        if (nfds == 1 && !bKeepRunning) break;
    }
    /* -------------------------------------------------- */
    /* let the OS do the cleanup */
    fprintf(stderr, "minitcpsrv on port %d terminates itself, %zu bytes written\n", targetPort, totalWritten);
    return 0;
}
