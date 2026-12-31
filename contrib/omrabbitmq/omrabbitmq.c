/* SPDX-License-Identifier: Apache-2.0 */
/* AMQP 0-9-1 output using rabbitmq-c.
 * Copyright 2026 Rainer Gerhards and Adiscon GmbH.
 *
 * Concurrency & Locking
 * Published action settings are immutable. Each worker owns a connection.
 * The monitor and publisher serialize all operations on it with a mutex.
 * Worker cleanup joins the monitor before destroying shared state.
 *
 * See COPYING.ASL20 for the Apache License, Version 2.0.
 */
#include "config.h"

#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#ifdef HAVE_RABBITMQ_C_AMQP_H
    #include <rabbitmq-c/amqp.h>
    #include <rabbitmq-c/framing.h>
    #include <rabbitmq-c/ssl_socket.h>
    #include <rabbitmq-c/tcp_socket.h>
#else
    #include <amqp.h>
    #include <amqp_framing.h>
    #include <amqp_ssl_socket.h>
    #include <amqp_tcp_socket.h>
#endif

#include "rsyslog.h"
#include "conf.h"
#include "datetime.h"
#include "errmsg.h"
#include "glbl.h"
#include "module-template.h"
#include "msg.h"
#include "rsconf.h"
#include "template.h"
#include "rsconf.h"

MODULE_TYPE_OUTPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("omrabbitmq")
DEF_OMOD_STATIC_DATA;
DEFobjCurrIf(datetime) DEFobjCurrIf(glbl)

    enum option {
        C_HOST,
        C_VHOST,
        C_USER,
        C_PASSWORD,
        C_CA,
        C_EXCHANGE,
        C_ROUTE,
        C_ROUTE_TEMPLATE,
        C_BODY_TEMPLATE,
        C_MIME,
        C_DELIVERY,
        C_RECOVERY,
        C_EXCHANGE_TYPE,
        C_PORT,
        C_HEARTBEAT,
        C_EXPIRATION,
        C_TLS,
        C_SSL_INIT,
        C_VERIFY_PEER,
        C_VERIFY_HOST,
        C_PROPERTIES,
        C_DURABLE,
        C_AUTO_DELETE,
        N_OPTIONS
    };

static struct cnfparamdescr options[N_OPTIONS] = {
    [C_HOST] = {"host", eCmdHdlrString, 0},
    [C_VHOST] = {"virtual_host", eCmdHdlrGetWord, 0},
    [C_USER] = {"user", eCmdHdlrGetWord, 0},
    [C_PASSWORD] = {"password", eCmdHdlrGetWord, 0},
    [C_CA] = {"ca_cert", eCmdHdlrGetWord, 0},
    [C_EXCHANGE] = {"exchange", eCmdHdlrGetWord, 0},
    [C_ROUTE] = {"routing_key", eCmdHdlrGetWord, 0},
    [C_ROUTE_TEMPLATE] = {"routing_key_template", eCmdHdlrGetWord, 0},
    [C_BODY_TEMPLATE] = {"body_template", eCmdHdlrGetWord, 0},
    [C_MIME] = {"content_type", eCmdHdlrGetWord, 0},
    [C_DELIVERY] = {"delivery_mode", eCmdHdlrGetWord, 0},
    [C_RECOVERY] = {"recover_policy", eCmdHdlrString, 0},
    [C_EXCHANGE_TYPE] = {"exchange_type", eCmdHdlrGetWord, 0},
    [C_PORT] = {"port", eCmdHdlrInt, 0},
    [C_HEARTBEAT] = {"heartbeat_interval", eCmdHdlrNonNegInt, 0},
    [C_EXPIRATION] = {"expiration", eCmdHdlrNonNegInt, 0},
    [C_TLS] = {"ssl", eCmdHdlrBinary, 0},
    [C_SSL_INIT] = {"init_openssl", eCmdHdlrBinary, 0},
    [C_VERIFY_PEER] = {"verify_peer", eCmdHdlrBinary, 0},
    [C_VERIFY_HOST] = {"verify_hostname", eCmdHdlrBinary, 0},
    [C_PROPERTIES] = {"populate_properties", eCmdHdlrBinary, 0},
    [C_DURABLE] = {"durable", eCmdHdlrBinary, 0},
    [C_AUTO_DELETE] = {"auto_delete", eCmdHdlrBinary, 0},
};

static struct cnfparamblk option_block = {CNFPARAMBLK_VERSION, N_OPTIONS, options};

typedef struct {
    const char *host;
    int port;
} broker_address;

typedef struct {
    char *text[C_PORT];
    broker_address brokers[2];
    int broker_count;
    int heartbeat;
    int delivery;
    int route_slot;
    int body_slot;
    int ssl;
    int verify_peer;
    int verify_host;
    int add_properties;
    int durable;
    int auto_delete;
    int check_interval;
    int short_interval;
    int short_limit;
    int grace_interval;
    int test_delay_ms;
    char expiration[32];
} instanceData;

typedef struct {
    instanceData *pData;
    pthread_mutex_t mutex;
    pthread_cond_t wakeup;
    pthread_t monitor;
    amqp_connection_state_t connection;
    int active;
    int preferred;
    unsigned int random_seed;
    int stop;
    uint64_t completed_probes;
    int short_failures;
    time_t preferred_since;
    time_t retry_at;
    time_t reconnect_at;
} wrkrInstanceData_t;

static const amqp_channel_t channel = 1;
static pthread_mutex_t preferred_lock = PTHREAD_MUTEX_INITIALIZER;
static int next_preferred = -1;

static const char *setting_or(const instanceData *config, enum option setting, const char *fallback) {
    return config->text[setting] == NULL ? fallback : config->text[setting];
}

static long long argument_number(const struct cnfparamvals *parsed, enum option setting, int fallback) {
    return parsed[setting].bUsed ? parsed[setting].val.d.n : fallback;
}

static int read_port(const char *text) {
    char *end;
    const long port = strtol(text, &end, 10);
    return end != text && *end == '\0' && port > 0 && port <= 65535 ? (int)port : 0;
}

static int parse_broker_list(instanceData *config, int default_port) {
    char *state = NULL;
    for (char *name = strtok_r(config->text[C_HOST], " \t", &state); name != NULL;
         name = strtok_r(NULL, " \t", &state)) {
        if (config->broker_count == 2) return 0;
        broker_address *const broker = &config->brokers[config->broker_count++];
        broker->host = name;
        broker->port = default_port;
        char *const colon = strrchr(name, ':');
        const char *port_suffix = NULL;
        if (name[0] == '[') {
            char *const end = strchr(name + 1, ']');
            if (end == NULL || (end[1] != '\0' && end[1] != ':')) return 0;
            if (end[1] == ':') port_suffix = end + 2;
            *end = '\0';
            broker->host = name + 1;
        } else if (colon != NULL && strchr(name, ':') == colon) {
            port_suffix = colon + 1;
            *colon = '\0';
        }
        if (port_suffix != NULL && (broker->port = read_port(port_suffix)) == 0) return 0;
        if (*broker->host == '\0') return 0;
    }
    return config->broker_count > 0;
}

static void read_retry_policy(instanceData *config) {
    const char *next = config->text[C_RECOVERY];
    int values[] = {60, 0, 3, 0};
    for (size_t i = 0; next != NULL && i < sizeof(values) / sizeof(values[0]); ++i) {
        char *end;
        long value = strtol(next, &end, 10);
        if (next == end) break;
        if (value > 0 && value <= INT_MAX) values[i] = (int)value;
        next = *end == ';' ? end + 1 : NULL;
    }
    config->check_interval = values[0];
    config->short_interval = values[1] > 0 ? values[1] : values[0] / 10;
    config->short_limit = values[2];
    config->grace_interval = values[3] > 0 ? values[3] : values[0] <= INT_MAX / 10 ? values[0] * 10 : INT_MAX;
}

static int channel_is_open(amqp_connection_state_t connection) {
    amqp_channel_open(connection, channel);
    return amqp_get_rpc_reply(connection).reply_type == AMQP_RESPONSE_NORMAL;
}

static int prepare_exchange(amqp_connection_state_t connection, const instanceData *config) {
    if (config->text[C_EXCHANGE_TYPE] == NULL) return 1;

    amqp_exchange_declare(connection, channel, amqp_cstring_bytes(config->text[C_EXCHANGE]),
                          amqp_cstring_bytes(config->text[C_EXCHANGE_TYPE]), 0, config->durable, config->auto_delete, 0,
                          amqp_empty_table);
    const amqp_rpc_reply_t response = amqp_get_rpc_reply(connection);
    if (response.reply_type == AMQP_RESPONSE_NORMAL) return 1;
    if (response.reply_type == AMQP_RESPONSE_SERVER_EXCEPTION && response.reply.id == AMQP_CHANNEL_CLOSE_METHOD) {
        const amqp_channel_close_t *const closed = response.reply.decoded;
        amqp_channel_close_ok_t ack = {0};
        const char *const reason =
            closed->reply_code == AMQP_PRECONDITION_FAILED ? "PRECONDITION_FAILED" : "broker closed the channel";
        LogMsg(0, RS_RET_OK, LOG_WARNING, "omrabbitmq: exchange declare failed %s", reason);
        return amqp_send_method(connection, channel, AMQP_CHANNEL_CLOSE_OK_METHOD, &ack) == AMQP_STATUS_OK &&
               channel_is_open(connection);
    }
    LogMsg(0, RS_RET_OK, LOG_WARNING, "omrabbitmq: disconnected while exchange declare");
    return 0;
}

#if AMQP_VERSION_MAJOR > 0 || AMQP_VERSION_MINOR >= 14
    #define HAVE_SYSTEM_CA_STORE 1 /* older rabbitmq-c cannot use the CA store of the system */
#endif

/* Select the CA certificates that the broker certificate is checked against.
 * Returns 0 if that fails; the reason has been reported then. */
static int set_trusted_ca(amqp_socket_t *socket, const instanceData *config) {
    if (config->text[C_CA] != NULL) {
        const int status = amqp_ssl_socket_set_cacert(socket, config->text[C_CA]);
        if (status == AMQP_STATUS_OK) return 1;
        LogMsg(0, RS_RET_SUSPENDED, LOG_WARNING, "omrabbitmq: cannot use ca_cert '%s': %s", config->text[C_CA],
               amqp_error_string2(status));
        return 0;
    }
#ifdef HAVE_SYSTEM_CA_STORE
    if (config->verify_peer) {
        const int status = amqp_ssl_socket_enable_default_verify_paths(socket);
        if (status != AMQP_STATUS_OK) {
            LogMsg(0, RS_RET_SUSPENDED, LOG_WARNING, "omrabbitmq: cannot use the CA certificates of the system: %s",
                   amqp_error_string2(status));
            return 0;
        }
    }
#endif
    return 1;
}

static amqp_connection_state_t connect_broker(const instanceData *config, int index) {
    const broker_address *const broker = &config->brokers[index];
    LogMsg(0, RS_RET_OK, LOG_INFO, "omrabbitmq: server %s port %d", broker->host, broker->port);
    amqp_connection_state_t connection = amqp_new_connection();
    if (connection == NULL) return NULL;

    amqp_socket_t *socket;
    if (config->ssl) {
        socket = amqp_ssl_socket_new(connection);
        if (socket != NULL) {
#if AMQP_VERSION_MAJOR == 0 && AMQP_VERSION_MINOR < 8
            /* These versions have one switch for both checks. Keep it on if one of them is wanted: with
             * some TLS libraries, turning it off also turns off the check of the certificate. */
            amqp_ssl_socket_set_verify(socket, config->verify_peer || config->verify_host);
#else
            amqp_ssl_socket_set_verify_peer(socket, config->verify_peer);
            amqp_ssl_socket_set_verify_hostname(socket, config->verify_host);
#endif
            if (!set_trusted_ca(socket, config)) goto failed;
        }
    } else {
        socket = amqp_tcp_socket_new(connection);
    }

    if (socket == NULL) goto failed;
#ifdef _AIX
    const int opened = amqp_socket_open(socket, broker->host, broker->port);
#else
    /* Older rabbitmq-c releases take mutable timeout pointers. */
    struct timeval connect_limit = {.tv_sec = 1};
    const int opened = amqp_socket_open_noblock(socket, broker->host, broker->port, &connect_limit);
#endif
    if (opened != AMQP_STATUS_OK) {
        /* With ssl="on", this is also where a refused broker certificate shows up. */
        LogMsg(0, RS_RET_SUSPENDED, LOG_WARNING, "omrabbitmq: cannot connect to server %s port %d: %s", broker->host,
               broker->port, amqp_error_string2(opened));
        goto failed;
    }
#if AMQP_VERSION_MAJOR > 0 || AMQP_VERSION_MINOR >= 9
    struct timeval handshake_limit = {.tv_sec = 2};
    struct timeval rpc_limit = {.tv_sec = 2};
    amqp_set_handshake_timeout(connection, &handshake_limit);
    amqp_set_rpc_timeout(connection, &rpc_limit);
#endif
    const int max_line = glbl.GetMaxLine(runConf);
    const int frame_size = max_line < 130000 ? 131072 : max_line > INT_MAX - 1072 ? INT_MAX : max_line + 1072;
    const amqp_rpc_reply_t login =
        amqp_login(connection, setting_or(config, C_VHOST, "/"), 1, frame_size, config->heartbeat,
                   AMQP_SASL_METHOD_PLAIN, setting_or(config, C_USER, ""), setting_or(config, C_PASSWORD, ""));
    if (login.reply_type == AMQP_RESPONSE_NORMAL && channel_is_open(connection) && prepare_exchange(connection, config))
        return connection;

failed:
    amqp_destroy_connection(connection);
    return NULL;
}

static void dispose_broker(amqp_connection_state_t connection, int graceful) {
    if (connection == NULL) return;
    if (graceful) amqp_connection_close(connection, AMQP_REPLY_SUCCESS);
    amqp_destroy_connection(connection);
}

static void close_broker(wrkrInstanceData_t *worker, int graceful) {
    dispose_broker(worker->connection, graceful);
    worker->connection = NULL;
}

static int broker_is_alive(amqp_connection_state_t connection) {
    struct timeval no_wait = {0};
    amqp_frame_t frame;
    int result;
    for (int i = 0; i < 16; ++i) {
        result = amqp_simple_wait_frame_noblock(connection, &frame, &no_wait);
        if (result == AMQP_STATUS_OK && frame.frame_type == AMQP_FRAME_METHOD) {
            if (frame.payload.method.id == AMQP_CONNECTION_CLOSE_METHOD) {
                amqp_connection_close_ok_t ack = {0};
                amqp_send_method(connection, 0, AMQP_CONNECTION_CLOSE_OK_METHOD, &ack);
                return 0;
            }
            if (frame.payload.method.id == AMQP_CHANNEL_CLOSE_METHOD) {
                amqp_channel_close_ok_t ack = {0};
                amqp_send_method(connection, channel, AMQP_CHANNEL_CLOSE_OK_METHOD, &ack);
                return 0;
            }
        }
        if (result != AMQP_STATUS_OK) {
            amqp_maybe_release_buffers(connection);
            return result == AMQP_STATUS_TIMEOUT;
        }
    }
    amqp_maybe_release_buffers(connection);
    return 1;
}

static void mark_lost(wrkrInstanceData_t *worker, time_t now) {
    const instanceData *const config = worker->pData;
    LogMsg(0, RS_RET_OK, LOG_WARNING, "omrabbitmq: Connection closed : reconnect");
    close_broker(worker, 0);
    worker->reconnect_at = now;
    if (worker->active == worker->preferred) {
        if (now - worker->preferred_since <= config->short_interval)
            ++worker->short_failures;
        else
            worker->short_failures = 0;
        if (worker->short_failures >= config->short_limit) {
            worker->retry_at = now + config->grace_interval;
            worker->short_failures = 0;
        }
    }
}

/* Spread retry attempts from workers and clients across the base interval. */
static time_t preferred_retry_delay(wrkrInstanceData_t *worker) {
    const uint64_t interval = (unsigned int)worker->pData->check_interval;
    const unsigned int jitter = (unsigned int)rand_r(&worker->random_seed);
    const uint64_t delay = interval / 2 + interval * jitter / RAND_MAX;
    return delay == 0 ? 1 : (time_t)delay;
}

/* Only the monitor dials. An in-progress candidate owns no active
 * connection state and does not hold the publisher mutex. */
static void probe_brokers(wrkrInstanceData_t *worker, int first, int attempts) {
    const instanceData *const config = worker->pData;
    amqp_connection_state_t candidate = NULL;
    int index = first;
    pthread_mutex_unlock(&worker->mutex);
    for (int attempt = 0; attempt < attempts; ++attempt) {
        index = (first + attempt) % config->broker_count;
        candidate = connect_broker(config, index);
        if (candidate != NULL) break;
    }
    pthread_mutex_lock(&worker->mutex);

    const time_t finished = time(NULL);
    amqp_connection_state_t retired = NULL;
    if (worker->stop) {
        retired = candidate;
    } else {
        if (candidate != NULL) {
            retired = worker->connection;
            worker->connection = candidate;
            worker->active = index;
            if (index == worker->preferred) worker->preferred_since = finished;
        }
        if (worker->connection == NULL) {
            worker->active = -1;
            worker->reconnect_at = finished + config->check_interval;
        } else if (worker->active != worker->preferred && worker->retry_at <= finished) {
            worker->retry_at = finished + preferred_retry_delay(worker);
        }
        ++worker->completed_probes;
        pthread_cond_broadcast(&worker->wakeup);
    }

    if (retired != NULL) {
        pthread_mutex_unlock(&worker->mutex);
        /* Flush the previously active connection on planned failback.
         * A candidate discarded during shutdown carried no messages. */
        dispose_broker(retired, retired != candidate);
        pthread_mutex_lock(&worker->mutex);
    }
}

static void *monitor_broker(void *arg) {
    wrkrInstanceData_t *const worker = arg;
    const instanceData *const config = worker->pData;
    pthread_mutex_lock(&worker->mutex);
    while (!worker->stop) {
        const time_t now = time(NULL);
        if (worker->connection != NULL && !broker_is_alive(worker->connection)) mark_lost(worker, now);
        if (worker->connection == NULL && now >= worker->reconnect_at) {
            const int first = config->broker_count == 2 && worker->active >= 0 ? 1 - worker->active : worker->preferred;
            probe_brokers(worker, first, config->broker_count);
        } else if (worker->connection != NULL && worker->active != worker->preferred && now >= worker->retry_at) {
            probe_brokers(worker, worker->preferred, 1);
        }

        if (!worker->stop) {
            const struct timespec deadline = {.tv_sec =
                                                  worker->connection == NULL ? worker->reconnect_at : time(NULL) + 1};
            pthread_cond_timedwait(&worker->wakeup, &worker->mutex, &deadline);
        }
    }
    pthread_mutex_unlock(&worker->mutex);
    return NULL;
}

/* Validate a connection after every wakeup before using it. Wait for
 * at most one recovery in addition to the initial dial, and only if
 * the publisher has no active connection to use. */
static int broker_ready(wrkrInstanceData_t *worker) {
    const uint64_t initial = worker->completed_probes;
    const uint64_t limit = initial + (initial == 0 ? 2 : 1);
    while (!worker->stop) {
        const time_t now = time(NULL);
        if (worker->connection != NULL) {
            if (broker_is_alive(worker->connection)) return 1;
            mark_lost(worker, now);
        }
        if (worker->completed_probes >= limit || worker->reconnect_at > now) break;
        pthread_cond_signal(&worker->wakeup);
        pthread_cond_wait(&worker->wakeup, &worker->mutex);
    }
    return 0;
}

BEGINcreateInstance
    CODESTARTcreateInstance;
ENDcreateInstance

BEGINfreeInstance
    CODESTARTfreeInstance;
    for (size_t i = 0; i < C_PORT; ++i) free(pData->text[i]);
ENDfreeInstance

BEGINcreateWrkrInstance
    CODESTARTcreateWrkrInstance;
    pWrkrData->active = -1;
    pWrkrData->random_seed = (unsigned int)getpid() ^ (unsigned int)((uintptr_t)pWrkrData >> 4);
    if (pData->broker_count == 2) {
        pthread_mutex_lock(&preferred_lock);
        if (next_preferred < 0) {
            struct timespec seed = {0};
            clock_gettime(CLOCK_REALTIME, &seed);
            pWrkrData->random_seed ^= (unsigned int)seed.tv_nsec;
            next_preferred = rand_r(&pWrkrData->random_seed) % 2;
        }
        pWrkrData->preferred = next_preferred;
        next_preferred = 1 - next_preferred;
        pthread_mutex_unlock(&preferred_lock);
    }
    int error = pthread_mutex_init(&pWrkrData->mutex, NULL);
    if (error == 0) {
        error = pthread_cond_init(&pWrkrData->wakeup, NULL);
        if (error == 0) {
            error = pthread_create(&pWrkrData->monitor, NULL, monitor_broker, pWrkrData);
            if (error != 0) pthread_cond_destroy(&pWrkrData->wakeup);
        }
        if (error != 0) pthread_mutex_destroy(&pWrkrData->mutex);
    }
    if (error != 0) {
        LogError(error, RS_RET_ERR, "omrabbitmq: unable to start broker monitor");
        free(pWrkrData);
        pWrkrData = NULL;
        iRet = RS_RET_ERR;
    }
ENDcreateWrkrInstance

BEGINfreeWrkrInstance
    CODESTARTfreeWrkrInstance;
    if (pWrkrData != NULL) {
        pthread_mutex_lock(&pWrkrData->mutex);
        pWrkrData->stop = 1;
        pthread_cond_broadcast(&pWrkrData->wakeup);
        pthread_mutex_unlock(&pWrkrData->mutex);
        pthread_join(pWrkrData->monitor, NULL);
        close_broker(pWrkrData, 1);
        pthread_cond_destroy(&pWrkrData->wakeup);
        pthread_mutex_destroy(&pWrkrData->mutex);
    }
ENDfreeWrkrInstance

BEGINtryResume
    CODESTARTtryResume;
    int cancel_state;
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &cancel_state);
    pthread_mutex_lock(&pWrkrData->mutex);
    if (!broker_ready(pWrkrData)) iRet = RS_RET_SUSPENDED;
    pthread_mutex_unlock(&pWrkrData->mutex);
    pthread_setcancelstate(cancel_state, NULL);
ENDtryResume

BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
    if (eFeat == sFEATURERepeatedMsgReduction) iRet = RS_RET_OK;
ENDisCompatibleWithFeature

BEGINdbgPrintInstInfo
    CODESTARTdbgPrintInstInfo;
    DBGPRINTF("omrabbitmq: exchange=%s brokers=%d\n", setting_or(pData, C_EXCHANGE, ""), pData->broker_count);
ENDdbgPrintInstInfo

enum { APP_ID = 4, N_FIELDS = 5 };

typedef struct {
    wrkrInstanceData_t *worker;
    const uchar *result[N_FIELDS];
    unsigned short owned[N_FIELDS];
} publish_resources;

static void release_properties(const publish_resources *resources) {
    for (size_t i = 0; i < N_FIELDS; ++i)
        if (resources->owned[i]) free((void *)resources->result[i]);
}

static void cancel_publish(void *arg) {
    publish_resources *const resources = arg;
    close_broker(resources->worker, 0);
    pthread_cond_signal(&resources->worker->wakeup);
    pthread_mutex_unlock(&resources->worker->mutex);
    release_properties(resources);
}

static int publish_on_broker(publish_resources *resources,
                             const char *route,
                             const amqp_basic_properties_t *properties,
                             amqp_bytes_t body,
                             int cancel_state) {
    wrkrInstanceData_t *const worker = resources->worker;
    const amqp_bytes_t exchange = amqp_cstring_bytes(worker->pData->text[C_EXCHANGE]);
    int result;

    /* The library's send can wait indefinitely. Keep the worker's
     * cancellation state during send and discard any partial command. */
    pthread_cleanup_push(cancel_publish, resources);
    pthread_setcancelstate(cancel_state, NULL);
    result =
        amqp_basic_publish(worker->connection, channel, exchange, amqp_cstring_bytes(route), 0, 0, properties, body);
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, NULL);
    pthread_cleanup_pop(0);
    return result;
}

BEGINdoAction
    CODESTARTdoAction;
    const instanceData *const config = pWrkrData->pData;
    if (config->test_delay_ms > 0) {
        int cancel_state;
        pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &cancel_state);
        pthread_mutex_lock(&pWrkrData->mutex);
        /* The fixture delays publication relative to the first broker
         * handshake, even if the monitor is scheduled late. */
        while (pWrkrData->completed_probes == 0 && !pWrkrData->stop)
            pthread_cond_wait(&pWrkrData->wakeup, &pWrkrData->mutex);
        pthread_mutex_unlock(&pWrkrData->mutex);
        pthread_setcancelstate(cancel_state, NULL);

        struct timespec delay = {.tv_sec = config->test_delay_ms / 1000,
                                 .tv_nsec = (long)(config->test_delay_ms % 1000) * 1000000};
        struct timespec remaining;
        while (nanosleep(&delay, &remaining) == -1 && errno == EINTR) delay = remaining;
    }
    smsg_t *const message = ((smsg_t **)pMsgData)[0];
    const char *const route = config->route_slot == 0 ? config->text[C_ROUTE] : (char *)ppString[config->route_slot];

    amqp_bytes_t body;
    const char *mime;
    if (config->body_slot == 0) {
        uchar *raw;
        int length;
        getRawMsg(message, &raw, &length);
        body = (amqp_bytes_t){.bytes = raw, .len = (size_t)length};
        mime = "plain/text";
    } else {
        body = amqp_cstring_bytes((char *)ppString[config->body_slot]);
        mime = config->text[C_BODY_TEMPLATE] == NULL ? "application/json"
                                                     : setting_or(config, C_MIME, config->text[C_BODY_TEMPLATE]);
    }

    amqp_basic_properties_t properties = {
        ._flags = AMQP_BASIC_CONTENT_TYPE_FLAG | AMQP_BASIC_DELIVERY_MODE_FLAG,
        .content_type = amqp_cstring_bytes(mime),
        .delivery_mode = (uint8_t)config->delivery,
    };
    if (config->expiration[0] != '\0') {
        properties.expiration = amqp_cstring_bytes(config->expiration);
        properties._flags |= AMQP_BASIC_EXPIRATION_FLAG;
    }

    const propid_t propids[N_FIELDS] = {PROP_SYSLOGFACILITY_TEXT, PROP_SYSLOGSEVERITY_TEXT, PROP_HOSTNAME,
                                        PROP_FROMHOST, PROP_SYSLOGTAG};
    const char *const headers[APP_ID] = {"facility", "severity", "hostname", "fromhost"};
    amqp_table_entry_t values[APP_ID];
    publish_resources resources = {.worker = pWrkrData};
    if (config->add_properties) {
        int count = 0;
        for (size_t i = 0; i < N_FIELDS; ++i) {
            msgPropDescr_t property = {.id = propids[i]};
            rs_size_t length = 0;
            resources.result[i] = MsgGetProp(message, NULL, &property, &length, &resources.owned[i], NULL);
            if (resources.result[i] == NULL || length <= 0) continue;
            const amqp_bytes_t bytes = {.bytes = (void *)resources.result[i], .len = (size_t)length};
            if (i == APP_ID) {
                properties.app_id = bytes;
                properties._flags |= AMQP_BASIC_APP_ID_FLAG;
            } else {
                values[count].key = amqp_cstring_bytes(headers[i]);
                values[count].value.kind = AMQP_FIELD_KIND_UTF8;
                values[count].value.value.bytes = bytes;
                ++count;
            }
        }
        if (count != 0) {
            properties.headers = (amqp_table_t){.num_entries = count, .entries = values};
            properties._flags |= AMQP_BASIC_HEADERS_FLAG;
        }
        properties.timestamp = (uint64_t)datetime.syslogTime2time_t(&message->tTIMESTAMP);
        properties._flags |= AMQP_BASIC_TIMESTAMP_FLAG;
    }

    int cancel_state;
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &cancel_state);
    pthread_mutex_lock(&pWrkrData->mutex);
    if (!broker_ready(pWrkrData)) {
        iRet = RS_RET_SUSPENDED;
    } else if (publish_on_broker(&resources, route, &properties, body, cancel_state) != AMQP_STATUS_OK) {
        mark_lost(pWrkrData, time(NULL));
        pthread_cond_signal(&pWrkrData->wakeup);
        iRet = RS_RET_SUSPENDED;
    }
    pthread_mutex_unlock(&pWrkrData->mutex);

    release_properties(&resources);
    pthread_setcancelstate(cancel_state, NULL);
ENDdoAction

static rsRetVal request_template(omodStringRequest_t *request, int slot, const char *name) {
    uchar *const duplicate = (uchar *)strdup(name);
    if (duplicate == NULL) return RS_RET_OUT_OF_MEMORY;
    return OMSRsetEntry(request, slot, duplicate, OMSR_NO_RQD_TPL_OPTS);
}

static rsRetVal check_settings(instanceData *config) {
    char *const route = config->text[C_ROUTE_TEMPLATE];
    char *const body = config->text[C_BODY_TEMPLATE];
    if (config->text[C_HOST] == NULL) {
        LogError(0, RS_RET_CONFIG_ERROR, "omrabbitmq: parameter host must be specified");
    } else if (route != NULL && tplFind(loadConf, route, strlen(route)) == NULL) {
        LogError(0, RS_RET_CONFIG_ERROR, "omrabbitmq: template '%s' used for routing key does not exist", route);
    } else if (config->text[C_EXCHANGE] == NULL) {
        LogError(0, RS_RET_CONFIG_ERROR, "omrabbitmq: parameter exchange must be specified");
    } else if (route == NULL && config->text[C_ROUTE] == NULL) {
        LogError(0, RS_RET_CONFIG_ERROR, "omrabbitmq: routing_key or routing_key_template must be specified");
    } else if (config->delivery == 0) {
        LogError(0, RS_RET_CONFIG_ERROR, "omrabbitmq: delivery_mode must be TRANSIENT or PERSISTENT");
    } else if (body != NULL && *body != '\0' && tplFind(loadConf, body, strlen(body)) == NULL) {
        LogError(0, RS_RET_CONFIG_ERROR, "omrabbitmq: template '%s' used for body does not exist", body);
    } else {
        return RS_RET_OK;
    }
    return RS_RET_CONFIG_ERROR;
}

BEGINnewActInst
    struct cnfparamvals *parsed = NULL;
    CODESTARTnewActInst;
    CHKiRet(createInstance(&pData));
    if ((parsed = nvlstGetParams(lst, &option_block, NULL)) == NULL) ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    for (size_t i = 0; i < C_PORT; ++i)
        if (parsed[i].bUsed) CHKmalloc(pData->text[i] = es_str2cstr(parsed[i].val.d.estr, NULL));

    const char *const delivery = setting_or(pData, C_DELIVERY, "PERSISTENT");
    if (strcasecmp(delivery, "PERSISTENT") == 0 || strcmp(delivery, "2") == 0)
        pData->delivery = 2;
    else if (strcasecmp(delivery, "TRANSIENT") == 0 || strcmp(delivery, "1") == 0)
        pData->delivery = 1;
    CHKiRet(check_settings(pData));

    const long long port = argument_number(parsed, C_PORT, 0);
    if (port < 0 || port > 65535 || !parse_broker_list(pData, port == 0 ? 5672 : (int)port)) {
        LogError(0, RS_RET_CONFIG_ERROR, "omrabbitmq: specify one or two valid broker addresses");
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }
    const long long heartbeat = argument_number(parsed, C_HEARTBEAT, 0);
    if (heartbeat > INT_MAX) {
        LogError(0, RS_RET_CONFIG_ERROR, "omrabbitmq: heartbeat_interval exceeds the rabbitmq-c integer range");
        ABORT_FINALIZE(RS_RET_CONFIG_ERROR);
    }
    read_retry_policy(pData);
    pData->heartbeat = (int)heartbeat;
    pData->ssl = argument_number(parsed, C_TLS, 0) != 0;
    /* Check the broker certificate unless the administrator asked for the old
     * default. The name in a certificate means nothing if the certificate is not
     * checked, so verify_hostname follows verify_peer. With the old default, only
     * an explicit setting turns it on. */
    const int verify_default = loadConf->globals.compatDefaultsSecure != COMPAT_DEFAULTS_SECURE_BACKWARD_COMPATIBLE;
    pData->verify_peer = argument_number(parsed, C_VERIFY_PEER, verify_default) != 0;
    pData->verify_host = argument_number(parsed, C_VERIFY_HOST, verify_default && pData->verify_peer) != 0;
#ifndef HAVE_SYSTEM_CA_STORE
    if (pData->ssl && pData->verify_peer && pData->text[C_CA] == NULL) {
        LogMsg(0, RS_RET_CONFIG_ERROR, LOG_WARNING,
               "omrabbitmq: ca_cert is not set, and the installed version of rabbitmq-c cannot use the CA "
               "certificates of the system. The broker certificate cannot be checked, so connections will fail. "
               "Set ca_cert, or verify_peer=\"off\" to accept any certificate");
    }
#endif
    pData->add_properties = argument_number(parsed, C_PROPERTIES, 0) != 0;
    pData->durable = argument_number(parsed, C_DURABLE, 0) != 0;
    pData->auto_delete = argument_number(parsed, C_AUTO_DELETE, 1) != 0;
    if (parsed[C_EXPIRATION].bUsed && parsed[C_EXPIRATION].val.d.n > 0)
        snprintf(pData->expiration, sizeof(pData->expiration), "%lld", parsed[C_EXPIRATION].val.d.n);

#if AMQP_VERSION_MAJOR == 0 && AMQP_VERSION_MINOR < 8
    if (pData->ssl && !argument_number(parsed, C_SSL_INIT, 0)) amqp_set_initialize_ssl_library(0);
#endif
    const char *const delay = getenv("OMRABBITMQ_TEST");
    if (delay != NULL) pData->test_delay_ms = atoi(delay);

    const char *const body = setting_or(pData, C_BODY_TEMPLATE, " StdJSONFmt");
    int slots = 1;
    if (pData->text[C_ROUTE_TEMPLATE] != NULL) pData->route_slot = slots++;
    if (*body != '\0') pData->body_slot = slots++;
    CODE_STD_STRING_REQUESTnewActInst(slots);
    CHKiRet(OMSRsetEntry(*ppOMSR, 0, NULL, OMSR_TPL_AS_MSG));
    if (pData->route_slot != 0) CHKiRet(request_template(*ppOMSR, pData->route_slot, pData->text[C_ROUTE_TEMPLATE]));
    if (pData->body_slot != 0) CHKiRet(request_template(*ppOMSR, pData->body_slot, body));

    CODE_STD_FINALIZERnewActInst;
    if (parsed != NULL) cnfparamvalsDestruct(parsed, &option_block);
ENDnewActInst

NO_LEGACY_CONF_parseSelectorAct

    BEGINmodExit CODESTARTmodExit;
objRelease(datetime, CORE_COMPONENT);
objRelease(glbl, CORE_COMPONENT);
ENDmodExit

BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_STD_OMOD_QUERIES;
    CODEqueryEtryPt_STD_OMOD8_QUERIES;
    CODEqueryEtryPt_STD_CONF2_OMOD_QUERIES;
ENDqueryEtryPt

BEGINmodInit()
    CODESTARTmodInit;
    *ipIFVersProvided = CURR_MOD_IF_VERSION;
    CODEmodInit_QueryRegCFSLineHdlr CHKiRet(objUse(datetime, CORE_COMPONENT));
    CHKiRet(objUse(glbl, CORE_COMPONENT));
ENDmodInit
