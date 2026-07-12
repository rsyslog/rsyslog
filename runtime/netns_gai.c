/* Resolver helpers with a namespace-compatible interface.
 *
 * Copyright 2026 Cisco Systems, Inc., and/or its affiliates.
 * Copyright 2026 Adiscon GmbH.
 *
 * This file is part of rsyslog.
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

#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rsyslog.h"
#include "netns_gai.h"

#ifdef HAVE_LIBNSGAI
    #if defined(__GNUC__)
        #pragma GCC diagnostic push
        #pragma GCC diagnostic ignored "-Wredundant-decls"
    #endif
    #include <nsgai.h>
    #if defined(__GNUC__)
        #pragma GCC diagnostic pop
    #endif
#endif /* HAVE_LIBNSGAI */

/**
 * @brief Resolve a node and service, optionally in a named network namespace.
 * @param node Hostname or numeric address to resolve, or NULL.
 * @param service Service name or port string to resolve, or NULL.
 * @param hints Optional getaddrinfo hints.
 * @param res Output result list on success. The caller must free it with
 *        netns_freeaddrinfo().
 * @param ns Namespace name to use for the lookup, or NULL/empty for the
 *        current thread namespace.
 * @return 0 on success, otherwise an EAI_* error code.
 */
int netns_getaddrinfo(
    const char *node, const char *service, const struct addrinfo *hints, struct addrinfo **res, const char *ns) {
#ifdef HAVE_LIBNSGAI
    const char *const effective_ns = (ns && *ns) ? ns : NULL;
    return nsgai_getaddrinfo_ns(effective_ns, node, service, hints, res);
#else /* ndef HAVE_LIBNSGAI */
    /* libc can reuse resolver sockets across calls. Keep its lookups in the
     * startup namespace; the transport handles socket placement separately. */
    (void)ns;
    return getaddrinfo(node, service, hints, res);
#endif /* ndef HAVE_LIBNSGAI */
}

/**
 * @brief Free an addrinfo list returned by netns_getaddrinfo().
 * @param res Result list to free. NULL is permitted.
 */
void netns_freeaddrinfo(struct addrinfo *res) {
    if (res == NULL) {
        return;
    }
#ifdef HAVE_LIBNSGAI
    nsgai_freeaddrinfo(res);
#else /* ndef HAVE_LIBNSGAI */
    freeaddrinfo(res);
#endif /* ndef HAVE_LIBNSGAI */
}

/**
 * @brief Convert an EAI_* resolver error into a human-readable string.
 * @param errcode Resolver error code returned by a netns_* resolver helper.
 * @return Static string describing @p errcode.
 */
const char *netns_gai_strerror(int errcode) {
#ifdef HAVE_LIBNSGAI
    return nsgai_gai_strerror(errcode);
#else /* ndef HAVE_LIBNSGAI */
    return gai_strerror(errcode);
#endif /* ndef HAVE_LIBNSGAI */
}

/**
 * @brief Reverse-resolve a socket address, optionally in a named namespace.
 * @param sa Socket address to inspect.
 * @param salen Length of @p sa.
 * @param host Output buffer for the host name or numeric address.
 * @param hostlen Size of @p host in bytes.
 * @param serv Output buffer for the service name or numeric port.
 * @param servlen Size of @p serv in bytes.
 * @param flags NI_* flags passed through to getnameinfo().
 * @param ns Namespace name to use for the lookup, or NULL/empty for the
 *        current thread namespace.
 * @return 0 on success, otherwise an EAI_* error code.
 */
int netns_getnameinfo(const struct sockaddr *sa,
                      socklen_t salen,
                      char *host,
                      socklen_t hostlen,
                      char *serv,
                      socklen_t servlen,
                      int flags,
                      const char *ns) {
    int savedCancelState;
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &savedCancelState);
#ifdef HAVE_LIBNSGAI
    const char *const effective_ns = (ns && *ns) ? ns : NULL;
    const int result = nsgai_getnameinfo_ns(effective_ns, sa, salen, host, hostlen, serv, servlen, flags);
#else /* ndef HAVE_LIBNSGAI */
    (void)ns;
    const int result = getnameinfo(sa, salen, host, hostlen, serv, servlen, flags);
#endif /* ndef HAVE_LIBNSGAI */
    pthread_setcancelstate(savedCancelState, NULL);
    return result;
}

#ifdef HAVE_GNU_GETADDRINFO_A
/**
 * @brief Submit one or more asynchronous resolver requests.
 * @param mode GNU getaddrinfo_a mode, typically GAI_WAIT or GAI_NOWAIT.
 * @param list Array of request pointers.
 * @param ent Number of entries in @p list.
 * @param sig Optional asynchronous completion notification.
 * @param ns Namespace name to use for the lookup, or NULL/empty for the
 *        current thread namespace.
 * @return 0 on submission success, otherwise an EAI_* error code.
 */
int netns_getaddrinfo_a(int mode, struct gaicb *list[__restrict_arr], int ent, struct sigevent *sig, const char *ns) {
    #ifdef HAVE_LIBNSGAI
    const char *const effective_ns = (ns && *ns) ? ns : NULL;
    return nsgai_getaddrinfo_a_ns(effective_ns, mode, list, ent, sig);
    #else /* ndef HAVE_LIBNSGAI */
    (void)ns;
    return getaddrinfo_a(mode, list, ent, sig);
    #endif /* ndef HAVE_LIBNSGAI */
}

/**
 * @brief Wait for one or more asynchronous resolver requests to complete.
 * @param list Array of request pointers to wait on.
 * @param ent Number of entries in @p list.
 * @param timeout Relative timeout, or NULL to wait indefinitely.
 * @return 0 if at least one request completed, otherwise an EAI_* code.
 */
int netns_gai_suspend(const struct gaicb *const list[], int ent, const struct timespec *timeout) {
    #ifdef HAVE_LIBNSGAI
    return nsgai_suspend(list, ent, timeout);
    #else /* ndef HAVE_LIBNSGAI */
    return gai_suspend(list, ent, timeout);
    #endif /* ndef HAVE_LIBNSGAI */
}

/**
 * @brief Query the completion state of an asynchronous resolver request.
 * @param req Request object previously passed to netns_getaddrinfo_a().
 * @return EAI_INPROGRESS while pending, 0 on success, or another EAI_* code.
 */
int netns_gai_error(struct gaicb *req) {
    #ifdef HAVE_LIBNSGAI
    return nsgai_error(req);
    #else /* ndef HAVE_LIBNSGAI */
    return gai_error(req);
    #endif /* ndef HAVE_LIBNSGAI */
}

/**
 * @brief Attempt to cancel one or more asynchronous resolver requests.
 * @param req Specific request to cancel, or NULL to cancel all outstanding
 *        requests in the active resolver backend.
 * @return GNU getaddrinfo_a cancellation status such as EAI_CANCELED,
 *         EAI_NOTCANCELED, or EAI_ALLDONE.
 */
int netns_gai_cancel(struct gaicb *req) {
    #ifdef HAVE_LIBNSGAI
    return nsgai_cancel(req);
    #else /* ndef HAVE_LIBNSGAI */
    return gai_cancel(req);
    #endif /* ndef HAVE_LIBNSGAI */
}
#endif /* HAVE_GNU_GETADDRINFO_A */

#ifdef HAVE_GNU_GETADDRINFO_A
typedef struct timed_gai_req_s {
    struct gaicb request;
    struct addrinfo hints;
    char *host;
    char *port;
    struct timed_gai_req_s *next;
} timed_gai_req_t;

static pthread_mutex_t pending_gai_mutex = PTHREAD_MUTEX_INITIALIZER;
static timed_gai_req_t *pending_gai_requests;

/**
 * @brief Release one owned asynchronous resolver request.
 * @param req Request to release.
 * @details Frees any resolver result, copied host and port strings, and the
 *        request allocation itself.
 */
static void pending_gai_req_free(timed_gai_req_t *req) {
    netns_freeaddrinfo(req->request.ar_result);
    free(req->host);
    free(req->port);
    free(req);
}

/* Timed-out requests still own resolver state. Reap them during later lookups
 * and wait for the rest before unloading the resolver module. */
static void pending_gai_reap(sbool wait) {
    const struct timespec no_wait = {0};
    pthread_mutex_lock(&pending_gai_mutex);
    timed_gai_req_t **entry = &pending_gai_requests;
    while (*entry != NULL) {
        timed_gai_req_t *const req = *entry;
        const struct gaicb *request = &req->request;
        int result;
        do {
            result = netns_gai_suspend(&request, 1, wait ? NULL : &no_wait);
        } while (wait && result == EAI_INTR);
        if (result == 0 || result == EAI_ALLDONE) {
            *entry = req->next;
            pending_gai_req_free(req);
        } else {
            entry = &req->next;
        }
    }
    pthread_mutex_unlock(&pending_gai_mutex);
}

static void pending_gai_defer(timed_gai_req_t *req) {
    pthread_mutex_lock(&pending_gai_mutex);
    req->next = pending_gai_requests;
    pending_gai_requests = req;
    pthread_mutex_unlock(&pending_gai_mutex);
}

static void free_timed_gai_result(void *arg) {
    struct addrinfo **res = arg;
    netns_freeaddrinfo(*res);
    *res = NULL;
}
#endif /* HAVE_GNU_GETADDRINFO_A */

int netns_getaddrinfo_timed(const char *node,
                            const char *service,
                            const struct addrinfo *hints,
                            struct addrinfo **res,
                            const struct timespec *timeout,
                            const char *ns) {
    *res = NULL;
#ifdef HAVE_GNU_GETADDRINFO_A
    if (timeout == NULL) {
        return netns_getaddrinfo(node, service, hints, res, ns);
    }

    timed_gai_req_t *req = calloc(1, sizeof(*req));
    if (req == NULL) {
        return EAI_MEMORY;
    }
    if ((node != NULL && (req->host = strdup(node)) == NULL) ||
        (service != NULL && (req->port = strdup(service)) == NULL)) {
        pending_gai_req_free(req);
        return EAI_MEMORY;
    }
    req->request.ar_name = req->host;
    req->request.ar_service = req->port;
    if (hints != NULL) {
        req->hints = *hints;
        req->request.ar_request = &req->hints;
    }

    int saved_cancel_state;
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &saved_cancel_state);
    pending_gai_reap(RSFALSE);
    struct gaicb *request = &req->request;
    int ret = netns_getaddrinfo_a(GAI_NOWAIT, &request, 1, NULL, ns);
    if (ret == 0) {
        const struct gaicb *pending = request;
        ret = netns_gai_suspend(&pending, 1, timeout);
        if (ret == 0 || ret == EAI_ALLDONE) {
            ret = netns_gai_error(request);
            if (ret == 0) {
                *res = request->ar_result;
                request->ar_result = NULL;
            }
        } else {
            pending_gai_defer(req);
            req = NULL;
        }
    }
    if (req != NULL) {
        pending_gai_req_free(req);
    }
    pthread_cleanup_push(free_timed_gai_result, res);
    pthread_setcancelstate(saved_cancel_state, NULL);
    pthread_cleanup_pop(0);
    return ret;
#else
    (void)timeout;
    return netns_getaddrinfo(node, service, hints, res, ns);
#endif
}

void netns_gai_cleanup(void) {
#ifdef HAVE_GNU_GETADDRINFO_A
    pending_gai_reap(RSTRUE);
#endif
}
