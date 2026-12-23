/* SPDX-License-Identifier: Apache-2.0 */

/* mmexternal.c
 * This core plugin is an interface module to message modification
 * modules written in languages other than C.
 *
 * Copyright 2014-2018 by Rainer Gerhards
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
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <signal.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <sys/uio.h>
#include <sys/stat.h>
#include <json.h>
#include "rsyslog.h"
#include "conf.h"
#include "syslogd-types.h"
#include "srUtils.h"
#include "module-template.h"
#include "msg.h"
#include "errmsg.h"
#include "cfsysline.h"
#include "glbl.h"
#include "rsconf.h"
#include "write_progress.h"


MODULE_TYPE_OUTPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("mmexternal")

/* Concurrency & Locking
 * ---------------------
 * By default each worker owns a private helper process context, so helper
 * pipes, response buffers, and debug-output fds stay in worker-local state.
 * When forceSingleInstance="on", pData owns one shared helper context and
 * pData->mut serializes startup, request/response exchange, and shutdown.
 * The optional errorFile is shared by all workers of an action:
 * pData->mutErrFile serializes the lazy open, each record write, and the
 * close on HUP. It is never held together with pData->mut's helper I/O
 * beyond a single record write.
 */

/* internal structures
 */
DEF_OMOD_STATIC_DATA;

typedef struct childProcessCtx_s {
    pid_t pid; /* pid of currently running process */
    int fdOutput; /* debug output fd (-1 if closed) */
    int fdPipeOut; /* file descriptor to write to */
    int fdPipeIn; /* fd we receive messages from the program (if we want to) */
    int bIsRunning; /* is binary currently running? 0-no, 1-yes */
    char *respBuf; /* buffer to read external plugin's response */
    size_t maxLenRespBuf; /* current maximum length of response buffer */
} childProcessCtx_t;

typedef struct _instanceData {
    uchar *szBinary; /* name of binary to call */
    char **aParams; /* Optional Parameters for binary command */
    int iParams; /* Holds the count of parameters if set*/
    int bForceSingleInst; /* only a single wrkr instance of program permitted? */
    int inputProp; /* what to provide as input to the external program? */
#define INPUT_MSG 0
#define INPUT_RAWMSG 1
#define INPUT_JSON 2
    int outputMode; /* what to expect from the external program? */
#define OUTPUT_JSON 0
#define OUTPUT_NONE 1
    long responseTimeout; /* milliseconds to wait for JSON response, 0 means forever */
    uchar *outputFileName; /* name of file for std[out/err] or NULL if to discard */
    pthread_mutex_t mut; /* make sure only one instance is active */
    uchar *errorFile; /* file for records of skipped messages, NULL if none */
    int fdErrFile; /* fd of errorFile or -1 if not (yet) open */
    pthread_mutex_t mutErrFile; /* serializes errorFile writes and HUP reopen */
    childProcessCtx_t *pSingleChildCtx; /* shared child process state when forceSingleInstance=on */
} instanceData;

typedef struct wrkrInstanceData {
    instanceData *pData;
    childProcessCtx_t *pChildCtx; /* child process context (shared or per-worker) */
} wrkrInstanceData_t;

typedef struct configSettings_s {
    uchar *szBinary; /* name of binary to call */
} configSettings_t;
static configSettings_t cs;

static rsRetVal allocChildCtx(childProcessCtx_t **const ppChildCtx);
static void freeChildCtx(childProcessCtx_t *const pChildCtx);
static void terminateChild(instanceData *__restrict__ const pData,
                           childProcessCtx_t *__restrict__ const pChildCtx,
                           const long timeoutMs);
static rsRetVal cleanupChild(instanceData *pData, childProcessCtx_t *pChildCtx);
static rsRetVal openPipe(instanceData *pData, childProcessCtx_t *pChildCtx);
static rsRetVal tryRestart(instanceData *pData, childProcessCtx_t *pChildCtx);
static rsRetVal processProgramReply(instanceData *__restrict__ const pData,
                                    childProcessCtx_t *__restrict__ const pChildCtx,
                                    smsg_t *const pMsg,
                                    const size_t requestLen,
                                    const char **const skipReason);


/* tables for interfacing with the v6 config system */
/* action (instance) parameters */
static struct cnfparamdescr actpdescr[] = {{"binary", eCmdHdlrString, CNFPARAM_REQUIRED},
                                           {"interface.input", eCmdHdlrString, 0},
                                           {"interface.output", eCmdHdlrString, 0},
                                           {"output", eCmdHdlrString, 0},
                                           {"responsetimeout", eCmdHdlrNonNegInt, 0},
                                           {"forcesingleinstance", eCmdHdlrBinary, 0},
                                           {"errorfile", eCmdHdlrString, 0}};
static struct cnfparamblk actpblk = {CNFPARAMBLK_VERSION, sizeof(actpdescr) / sizeof(struct cnfparamdescr), actpdescr};

BEGINinitConfVars /* (re)set config variables to default values */
    CODESTARTinitConfVars;
    cs.szBinary = NULL; /* name of binary to call */
ENDinitConfVars

/* config settings */

BEGINcreateInstance
    CODESTARTcreateInstance;
    pData->inputProp = INPUT_MSG;
    pData->outputMode = OUTPUT_JSON;
    pData->responseTimeout = 0;
    pData->errorFile = NULL;
    pData->fdErrFile = -1;
    pthread_mutex_init(&pData->mut, NULL);
    pthread_mutex_init(&pData->mutErrFile, NULL);
ENDcreateInstance

BEGINcreateWrkrInstance
    CODESTARTcreateWrkrInstance;
    pWrkrData->pChildCtx = NULL;
    if (pWrkrData->pData->bForceSingleInst) {
        pWrkrData->pChildCtx = pWrkrData->pData->pSingleChildCtx;
    } else {
        iRet = allocChildCtx(&pWrkrData->pChildCtx);
    }
ENDcreateWrkrInstance


BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
    if (eFeat == sFEATURERepeatedMsgReduction) iRet = RS_RET_OK;
ENDisCompatibleWithFeature


BEGINfreeInstance
    int i;
    CODESTARTfreeInstance;
    if (pData->pSingleChildCtx != NULL) {
        if (pData->pSingleChildCtx->bIsRunning) {
            terminateChild(pData, pData->pSingleChildCtx, 1000);
        }
        freeChildCtx(pData->pSingleChildCtx);
    }
    free(pData->szBinary);
    free(pData->outputFileName);
    if (pData->fdErrFile != -1) close(pData->fdErrFile);
    free(pData->errorFile);
    pthread_mutex_destroy(&pData->mutErrFile);
    if (pData->aParams != NULL) {
        for (i = 0; i < pData->iParams; i++) {
            free(pData->aParams[i]);
        }
        free(pData->aParams);
    }
    pthread_mutex_destroy(&pData->mut);
ENDfreeInstance

BEGINfreeWrkrInstance
    CODESTARTfreeWrkrInstance;
    if (!pWrkrData->pData->bForceSingleInst && pWrkrData->pChildCtx != NULL) {
        if (pWrkrData->pChildCtx->bIsRunning) {
            terminateChild(pWrkrData->pData, pWrkrData->pChildCtx, 1000);
        }
        freeChildCtx(pWrkrData->pChildCtx);
    }
ENDfreeWrkrInstance


BEGINdbgPrintInstInfo
    CODESTARTdbgPrintInstInfo;
ENDdbgPrintInstInfo


BEGINtryResume
    CODESTARTtryResume;
ENDtryResume


/* As this is just a debug function, we only make
 * best effort to write the message but do *not* try very
 * hard to handle errors. -- rgerhards, 2014-01-16
 */
static void writeOutputDebug(instanceData *__restrict__ const pData,
                             childProcessCtx_t *__restrict__ const pChildCtx,
                             const char *__restrict__ const buf,
                             const ssize_t lenBuf) {
    char errStr[1024];
    ssize_t r;

    if (pData->outputFileName == NULL) goto done;

    if (pChildCtx->fdOutput == -1) {
        pChildCtx->fdOutput = open((char *)pData->outputFileName, O_WRONLY | O_APPEND | O_CREAT, 0600);
        if (pChildCtx->fdOutput == -1) {
            DBGPRINTF("mmexternal: error opening output file %s: %s\n", pData->outputFileName,
                      rs_strerror_r(errno, errStr, sizeof(errStr)));
            goto done;
        }
    }

    r = write(pChildCtx->fdOutput, buf, (size_t)lenBuf);
    if (r != lenBuf) {
        DBGPRINTF(
            "mmexternal: problem writing output file %s: bytes "
            "requested %lld, written %lld, msg: %s\n",
            pData->outputFileName, (long long)lenBuf, (long long)r, rs_strerror_r(errno, errStr, sizeof(errStr)));
    }
done:
    return;
}


static rsRetVal allocChildCtx(childProcessCtx_t **const ppChildCtx) {
    DEFiRet;

    CHKmalloc(*ppChildCtx = calloc(1, sizeof(childProcessCtx_t)));
    (*ppChildCtx)->fdOutput = -1;
    (*ppChildCtx)->fdPipeOut = -1;
    (*ppChildCtx)->fdPipeIn = -1;

finalize_it:
    RETiRet;
}


static void freeChildCtx(childProcessCtx_t *const pChildCtx) {
    if (pChildCtx == NULL) {
        return;
    }
    free(pChildCtx->respBuf);
    free(pChildCtx);
}


static void waitForChildExit(instanceData *__restrict__ const pData,
                             childProcessCtx_t *__restrict__ const pChildCtx,
                             const long timeoutMs) {
    int status;
    int ret = -1;
    long counter;

    counter = timeoutMs / 10;
    while ((ret = waitpid(pChildCtx->pid, &status, WNOHANG)) == 0 && counter > 0) {
        srSleep(0, 10000);
        --counter;
    }

    if (ret == 0) {
        if (kill(pChildCtx->pid, SIGKILL) == -1) {
            LogError(errno, RS_RET_SYS_ERR, "mmexternal: could not send SIGKILL to child process");
            return;
        }
        ret = waitpid(pChildCtx->pid, &status, 0);
    }

    /* waitpid may fail with ECHILD if rsyslogd's main loop already reaped the child. */
    if (ret == pChildCtx->pid) {
        glblReportChildProcessExit(runConf, pData->szBinary, pChildCtx->pid, status);
    }
}


static void closeChildPipes(childProcessCtx_t *__restrict__ const pChildCtx) {
    if (pChildCtx->fdOutput != -1) {
        close(pChildCtx->fdOutput);
        pChildCtx->fdOutput = -1;
    }
    if (pChildCtx->fdPipeIn != -1) {
        close(pChildCtx->fdPipeIn);
        pChildCtx->fdPipeIn = -1;
    }
    if (pChildCtx->fdPipeOut != -1) {
        close(pChildCtx->fdPipeOut);
        pChildCtx->fdPipeOut = -1;
    }
}


static void terminateChild(instanceData *__restrict__ const pData,
                           childProcessCtx_t *__restrict__ const pChildCtx,
                           const long timeoutMs) {
    if (pChildCtx->bIsRunning == 0) return;

    if (kill(pChildCtx->pid, SIGTERM) == -1) {
        LogError(errno, RS_RET_SYS_ERR, "mmexternal: could not send SIGTERM to child process");
    }
    closeChildPipes(pChildCtx);
    waitForChildExit(pData, pChildCtx, timeoutMs);
    pChildCtx->bIsRunning = 0;
}


static size_t getMaxResponseSize(const size_t requestLen) {
    const size_t maxLine = (size_t)glblGetMaxLine(runConf);
    const size_t inputSize = requestLen > maxLine ? requestLen : maxLine;
    /* Full JSON requests can exceed maxLine. Allow six bytes per escaped
     * input byte plus space for field names and JSON structure. */
    return inputSize > (SIZE_MAX - 4096) / 6 ? SIZE_MAX : inputSize * 6 + 4096;
}

/* Get reply from external program. Note that we *must* receive one
 * reply for each message sent (half-duplex protocol). As such, the last
 * char we read MUST be \n ... we cannot have multiple LF as this is
 * forbidden by the plugin interface. We cannot have multiple responses
 * for multiple messages, as we are in half-duplex mode! This makes
 * things quite a bit simpler. So don't think the simple code does
 * not handle those border-cases that are describe to cannot exist!
 */
static rsRetVal processProgramReply(instanceData *__restrict__ const pData,
                                    childProcessCtx_t *__restrict__ const pChildCtx,
                                    smsg_t *const pMsg,
                                    const size_t requestLen,
                                    const char **const skipReason) {
    DEFiRet;
    ssize_t r;
    size_t numCharsRead;
    size_t newSize;
    size_t maxResponseSize;
    char *newptr;
    struct pollfd fdToPoll[1];
    struct timespec responseDeadline = {0};
    long pollTimeout;

    if (pData->outputMode == OUTPUT_NONE) {
        FINALIZE;
    }

    numCharsRead = 0;
    maxResponseSize = getMaxResponseSize(requestLen);
    fdToPoll[0].fd = pChildCtx->fdPipeIn;
    fdToPoll[0].events = POLLIN;
    if (pData->responseTimeout > 0) {
        timeoutComp(&responseDeadline, pData->responseTimeout);
    }
    do {
        size_t capacity;
        if (numCharsRead >= maxResponseSize - 1) {
            LogMsg(0, RS_RET_ERR, LOG_WARNING,
                   "mmexternal: program '%s' (pid %ld) exceeded the response limit "
                   "(%zu bytes); will be restarted and current message skipped",
                   pData->szBinary, (long)pChildCtx->pid, maxResponseSize);
            terminateChild(pData, pChildCtx, 1000);
            *skipReason = "response too long";
            ABORT_FINALIZE(RS_RET_DATAFAIL);
        }
        if (pChildCtx->maxLenRespBuf <= numCharsRead + 1) {
            newSize = maxResponseSize - numCharsRead > 4096 ? numCharsRead + 4096 : maxResponseSize;
            if ((newptr = realloc(pChildCtx->respBuf, newSize)) == NULL) {
                LogError(errno, RS_RET_OUT_OF_MEMORY,
                         "mmexternal: could not grow response buffer for program '%s'; "
                         "will restart helper and skip current message",
                         pData->szBinary);
                terminateChild(pData, pChildCtx, 1000);
                *skipReason = "out of memory for response";
                ABORT_FINALIZE(RS_RET_DATAFAIL);
            }
            pChildCtx->respBuf = newptr;
            pChildCtx->maxLenRespBuf = newSize;
        }
        if (pData->responseTimeout > 0) {
            pollTimeout = timeoutVal(&responseDeadline);
#if LONG_MAX > INT_MAX
            if (pollTimeout > INT_MAX) {
                pollTimeout = INT_MAX;
            }
#endif
            const int pollRet = poll(fdToPoll, 1, (int)pollTimeout);
            if (pollRet == -1) {
                if (errno == EINTR) continue;
                LogError(errno, RS_RET_SYS_ERR, "mmexternal: error polling for response from program");
                ABORT_FINALIZE(RS_RET_SYS_ERR);
            } else if (pollRet == 0) {
                LogMsg(0, RS_RET_TIMED_OUT, LOG_WARNING,
                       "mmexternal: program '%s' (pid %ld) did not respond within timeout (%ld ms); "
                       "will be restarted and current message skipped",
                       pData->szBinary, (long)pChildCtx->pid, pData->responseTimeout);
                terminateChild(pData, pChildCtx, 1000);
                *skipReason = "response timeout";
                ABORT_FINALIZE(RS_RET_DATAFAIL);
            }
        }
        /* A previous request may have allocated a larger buffer. */
        capacity = pChildCtx->maxLenRespBuf < maxResponseSize ? pChildCtx->maxLenRespBuf : maxResponseSize;
        r = read(pChildCtx->fdPipeIn, pChildCtx->respBuf + numCharsRead, capacity - numCharsRead - 1);
        if (r > 0) {
            numCharsRead += r;
            pChildCtx->respBuf[numCharsRead] = '\0'; /* space reserved in read! */
            if (pData->responseTimeout > 0 && timeoutVal(&responseDeadline) <= 0 &&
                pChildCtx->respBuf[numCharsRead - 1] != '\n') {
                LogMsg(0, RS_RET_TIMED_OUT, LOG_WARNING,
                       "mmexternal: program '%s' (pid %ld) did not respond within timeout (%ld ms); "
                       "will be restarted and current message skipped",
                       pData->szBinary, (long)pChildCtx->pid, pData->responseTimeout);
                terminateChild(pData, pChildCtx, 1000);
                *skipReason = "response timeout";
                ABORT_FINALIZE(RS_RET_DATAFAIL);
            }
        } else if (r == 0) {
            LogMsg(0, RS_RET_READ_ERR, LOG_WARNING,
                   "mmexternal: program '%s' (pid %ld) terminated while returning a response; "
                   "will be restarted and current message skipped",
                   pData->szBinary, (long)pChildCtx->pid);
            cleanupChild(pData, pChildCtx);
            *skipReason = "program terminated while responding";
            ABORT_FINALIZE(RS_RET_DATAFAIL);
        } else if (errno == EINTR) {
            continue;
        } else {
            LogError(errno, RS_RET_READ_ERR,
                     "mmexternal: error reading response from program '%s'; "
                     "will restart helper and skip current message",
                     pData->szBinary);
            terminateChild(pData, pChildCtx, 1000);
            *skipReason = "error reading response";
            ABORT_FINALIZE(RS_RET_DATAFAIL);
        }
    } while (numCharsRead == 0 || pChildCtx->respBuf[numCharsRead - 1] != '\n');

    writeOutputDebug(pData, pChildCtx, pChildCtx->respBuf, (ssize_t)numCharsRead);
    /* strip LF, which is not part of the JSON message but framing */
    pChildCtx->respBuf[numCharsRead - 1] = '\0';
    iRet = MsgSetPropsViaJSON(pMsg, (uchar *)pChildCtx->respBuf);
    if (iRet != RS_RET_OK) {
        LogError(0, iRet, "mmexternal: invalid reply '%s' from program '%s'", pChildCtx->respBuf, pData->szBinary);
        /* the message continues unmodified, so treat it like any other skip */
        *skipReason = "invalid reply";
        ABORT_FINALIZE(RS_RET_DATAFAIL);
    }

finalize_it:
    RETiRet;
}


/* execute the child process (must be called in child context
 * after fork).
 * Note: all output will go to std[err/out] of the **child**, so
 * rsyslog will never see it except as script output. Do NOT
 * use dbgprintf() or LogError() and friends.
 */
static void __attribute__((noreturn)) execBinary(instanceData *pData, const int fdStdin, const int fdStdOutErr) {
    int i;
    int fdDevNull = -1;
    struct sigaction sigAct;
    sigset_t set;
    char *newenviron[] = {NULL};

    if (dup2(fdStdin, STDIN_FILENO) == -1) {
        perror("mmexternal: dup() stdin failed\n");
    }
    if (fdStdOutErr == -1) {
        fdDevNull = open("/dev/null", O_WRONLY);
        if (fdDevNull == -1) {
            perror("mmexternal: open(/dev/null) failed\n");
        }
    }
    const int targetFd = (fdStdOutErr == -1) ? fdDevNull : fdStdOutErr;
    if (targetFd != -1) {
        if (dup2(targetFd, STDOUT_FILENO) == -1) {
            perror("mmexternal: dup() stdout failed\n");
        }
        if (dup2(targetFd, STDERR_FILENO) == -1) {
            perror("mmexternal: dup() stderr failed\n");
        }
    }

    /* we close all file handles as we fork soon
     * Is there a better way to do this? - mail me! rgerhards@adiscon.com
     */
#ifndef VALGRIND /* we can not use this with valgrind - too many errors... */
    for (i = 3; i <= 65535; ++i) close(i);
#endif
    /* The pipe ends are now available as 0/1/2. Close the original
     * descriptors explicitly, because the loop above is skipped in VALGRIND
     * builds: a leftover copy of the reply pipe's write end would keep
     * rsyslog from ever seeing EOF when the helper closes stdout.
     */
    if (fdStdin > STDERR_FILENO) close(fdStdin);
    if (fdStdOutErr > STDERR_FILENO) close(fdStdOutErr);
    if (fdDevNull > STDERR_FILENO) close(fdDevNull);

    /* reset signal handlers to default */
    memset(&sigAct, 0, sizeof(sigAct));
    sigemptyset(&sigAct.sa_mask);
    sigAct.sa_handler = SIG_DFL;
    for (i = 1; i < NSIG; ++i) sigaction(i, &sigAct, NULL);
    /* we need to block SIGINT, otherwise the external program is cancelled when we are
     * stopped in debug mode.
     */
    sigAct.sa_handler = SIG_IGN;
    sigaction(SIGINT, &sigAct, NULL);
    sigemptyset(&set);
    sigprocmask(SIG_SETMASK, &set, NULL);

    alarm(0);

    /* finally exec child */
    execve((char *)pData->szBinary, pData->aParams, newenviron);

    /* we should never reach this point, but if we do, we complain and terminate */
    char errstr[1024];
    char errbuf[2048];
    rs_strerror_r(errno, errstr, sizeof(errstr));
    errstr[sizeof(errstr) - 1] = '\0';
    const size_t lenbuf =
        snprintf(errbuf, sizeof(errbuf), "mmexternal: failed to execute binary '%s': %s\n", pData->szBinary, errstr);
    errbuf[sizeof(errbuf) - 1] = '\0';
    if (write(2, errbuf, lenbuf) != (ssize_t)lenbuf) {
        /* just keep static analyzers happy... */
        exit(2);
    }
    exit(1);
}


/* creates a pipe and starts program, uses pipe as stdin for program.
 * rgerhards, 2009-04-01
 */
static rsRetVal openPipe(instanceData *pData, childProcessCtx_t *pChildCtx) {
    int pipestdin[2];
    int pipestdout[2];
    int useOutputPipe = pData->outputMode != OUTPUT_NONE;
    pid_t cpid;
    DEFiRet;

    if (pipe(pipestdin) == -1) {
        ABORT_FINALIZE(RS_RET_ERR_CREAT_PIPE);
    }
    if (useOutputPipe && pipe(pipestdout) == -1) {
        ABORT_FINALIZE(RS_RET_ERR_CREAT_PIPE);
    }

    DBGPRINTF("mmexternal: executing program '%s' with '%d' parameters\n", pData->szBinary, pData->iParams);

    /* final sanity check */
    assert(pData->szBinary != NULL);
    assert(pData->aParams != NULL);

    /* NO OUTPUT AFTER FORK! */
    cpid = fork();
    if (cpid == -1) {
        ABORT_FINALIZE(RS_RET_ERR_FORK);
    }
    pChildCtx->pid = cpid;

    if (cpid == 0) {
        /* we are now the child, just exec the binary. */
        close(pipestdin[1]); /* close those pipe "ports" that */
        if (useOutputPipe) {
            close(pipestdout[0]); /* we don't need */
            execBinary(pData, pipestdin[0], pipestdout[1]);
        } else {
            execBinary(pData, pipestdin[0], -1);
        }
        /*NO CODE HERE - WILL NEVER BE REACHED!*/
    }

    DBGPRINTF("mmexternal: child has pid %d\n", (int)cpid);
    if (useOutputPipe) {
        pChildCtx->fdPipeIn = pipestdout[0];
        close(pipestdout[1]);
    }
    close(pipestdin[0]);
    pChildCtx->pid = cpid;
    pChildCtx->fdPipeOut = pipestdin[1];
    pChildCtx->bIsRunning = 1;
finalize_it:
    RETiRet;
}


/* clean up after a child pipe closes
 */
static rsRetVal cleanupChild(instanceData *pData, childProcessCtx_t *pChildCtx) {
    DEFiRet;

    assert(pChildCtx->bIsRunning == 1);
    /* A helper that has closed stdout may still be waiting for EOF on stdin. */
    closeChildPipes(pChildCtx);
    waitForChildExit(pData, pChildCtx, 1000);
    pChildCtx->bIsRunning = 0;
    RETiRet;
}


/* try to restart the binary when it has stopped.
 */
static rsRetVal tryRestart(instanceData *pData, childProcessCtx_t *pChildCtx) {
    DEFiRet;
    assert(pChildCtx->bIsRunning == 0);

    iRet = openPipe(pData, pChildCtx);
    RETiRet;
}

/* Append one JSON Lines record for a message that was passed on without
 * modification because the helper could not process it. Only done if the
 * errorFile parameter is set. Errors are logged, never propagated: the
 * record is diagnostic and must not stall message processing.
 */
static void writeSkipRecord(instanceData *__restrict__ const pData,
                            smsg_t *__restrict__ const pMsg,
                            const char *const reason) {
    struct json_object *rec = NULL;
    uchar *raw = NULL;
    int lenRaw = 0;
    const char *rendered;
    size_t len;
    ssize_t wr;

    if (pData->errorFile == NULL) return;
    if ((rec = json_object_new_object()) == NULL) goto done;
    json_object_object_add(rec, "binary", json_object_new_string((char *)pData->szBinary));
    json_object_object_add(rec, "reason", json_object_new_string(reason == NULL ? "unknown" : reason));
    getRawMsg(pMsg, &raw, &lenRaw);
    json_object_object_add(rec, "rawmsg", json_object_new_string_len((char *)raw, lenRaw));
    rendered = json_object_to_json_string_ext(rec, JSON_C_TO_STRING_PLAIN);
    if (rendered == NULL) goto done;
    len = strlen(rendered);

    pthread_mutex_lock(&pData->mutErrFile);
    if (pData->fdErrFile == -1) {
        pData->fdErrFile = open((char *)pData->errorFile, O_WRONLY | O_CREAT | O_APPEND | O_LARGEFILE | O_CLOEXEC,
                                S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP);
        if (pData->fdErrFile == -1) {
            LogError(errno, RS_RET_ERR, "mmexternal: error opening error file %s", pData->errorFile);
        }
    }
    if (pData->fdErrFile != -1) {
        const struct iovec iov[2] = {{(void *)rendered, len}, {(void *)"\n", 1}};
        wr = writev(pData->fdErrFile, iov, 2);
        if (wr != (ssize_t)(len + 1)) {
            LogError(errno, RS_RET_IO_ERROR, "mmexternal: error writing error file %s", pData->errorFile);
        }
    }
    pthread_mutex_unlock(&pData->mutErrFile);
done:
    if (rec != NULL) json_object_put(rec);
}


/* write to pipe
 * note that we do not try to run block-free. If the users fears something
 * may block (and this not be acceptable), the action should be run on its
 * own action queue.
 */
static rsRetVal callExtProg(instanceData *__restrict__ const pData,
                            childProcessCtx_t *__restrict__ const pChildCtx,
                            smsg_t *__restrict__ const pMsg) {
    ssize_t lenWritten;
    int lenWrite;
    struct writeProgress progress = {0};
    int i_iov;
    struct iovec iov[2];
    int bFreeInputstr = 1; /* we must only free if it does not point to msg-obj mem! */
    const uchar *inputstr = NULL; /* string to be processed by external program */
    const char *skipReason = NULL; /* set when the current message is skipped */
    DEFiRet;

    if (pData->inputProp == INPUT_MSG) {
        inputstr = getMSG(pMsg);
        lenWrite = getMSGLen(pMsg);
        bFreeInputstr = 0;
    } else if (pData->inputProp == INPUT_RAWMSG) {
        getRawMsg(pMsg, (uchar **)&inputstr, &lenWrite);
        bFreeInputstr = 0;
    } else {
        CHKmalloc(inputstr = msgGetJSONMESG(pMsg));
        lenWrite = strlen((const char *)inputstr);
    }

    /* With responseTimeout set, the same deadline also bounds writing the
     * request, so a helper that stops reading cannot block the action. */
    struct timespec writeDeadline = {0};
    const int bTimedWrite = pData->responseTimeout > 0 && pData->outputMode != OUTPUT_NONE;
    if (bTimedWrite) timeoutComp(&writeDeadline, pData->responseTimeout);
    do {
        if (bTimedWrite) {
            /* re-checked each round: a restarted helper has a new pipe */
            const int flags = fcntl(pChildCtx->fdPipeOut, F_GETFL);
            if (flags < 0 || fcntl(pChildCtx->fdPipeOut, F_SETFL, flags | O_NONBLOCK) < 0) {
                LogError(errno, RS_RET_ERR_WRITE_PIPE, "mmexternal: cannot set program pipe to nonblocking mode");
                ABORT_FINALIZE(RS_RET_ERR_WRITE_PIPE);
            }
        }
        DBGPRINTF("mmexternal: writing to prog (fd %d, offset %d): %s\n", pChildCtx->fdPipeOut, (int)progress.offset,
                  inputstr);
        i_iov = 0;
        if (progress.offset < (size_t)lenWrite) {
            iov[0].iov_base = (char *)inputstr + progress.offset;
            iov[0].iov_len = lenWrite - progress.offset;
            ++i_iov;
        }
        iov[i_iov].iov_base = (void *)"\n";
        iov[i_iov].iov_len = 1;
        lenWritten = writev(pChildCtx->fdPipeOut, iov, i_iov + 1);
        if (lenWritten == -1) {
            switch (errno) {
                case EINTR:
                    continue;
                case EAGAIN:
#if EWOULDBLOCK != EAGAIN
                case EWOULDBLOCK:
#endif
                    if (bTimedWrite) {
                        /* pipe full: wait for room, but only until the deadline */
                        struct pollfd out = {.fd = pChildCtx->fdPipeOut, .events = POLLOUT};
                        const long left = timeoutVal(&writeDeadline);
                        const int rc = left > 0 ? poll(&out, 1, left > INT_MAX ? INT_MAX : (int)left) : 0;
                        if (rc > 0 || (rc < 0 && errno == EINTR)) continue;
                        LogMsg(0, RS_RET_TIMED_OUT, LOG_WARNING,
                               "mmexternal: program '%s' (pid %ld) did not accept the request within timeout (%ld ms); "
                               "will be restarted and current message skipped",
                               pData->szBinary, (long)pChildCtx->pid, pData->responseTimeout);
                        terminateChild(pData, pChildCtx, 1000);
                        skipReason = "request write timeout";
                        ABORT_FINALIZE(RS_RET_DATAFAIL);
                    }
                    LogError(errno, RS_RET_ERR_WRITE_PIPE, "mmexternal: error sending message to program");
                    ABORT_FINALIZE(RS_RET_ERR_WRITE_PIPE);
                    break;
                case EPIPE:
                    CHKiRet(cleanupChild(pData, pChildCtx));
                    if (!restartRequest(&progress)) {
                        LogMsg(0, RS_RET_ERR_WRITE_PIPE, LOG_WARNING,
                               "mmexternal: program '%s' stopped twice during one request, skipping current message",
                               pData->szBinary);
                        skipReason = "program stopped twice during one request";
                        ABORT_FINALIZE(RS_RET_DATAFAIL);
                    }
                    CHKiRet(tryRestart(pData, pChildCtx));
                    break;
                default:
                    LogError(errno, RS_RET_ERR_WRITE_PIPE, "mmexternal: error sending message to program");
                    ABORT_FINALIZE(RS_RET_ERR_WRITE_PIPE);
                    break;
            }
        } else {
            progress.offset += lenWritten;
        }
    } while (progress.offset < (size_t)lenWrite + 1);

    CHKiRet(processProgramReply(pData, pChildCtx, pMsg, (size_t)lenWrite, &skipReason));

finalize_it:
    /* A skipped message continues unmodified; record it if requested. */
    if (iRet == RS_RET_DATAFAIL) {
        writeSkipRecord(pData, pMsg, skipReason);
        iRet = RS_RET_OK;
    }
    /* we need to free json input strings, only. All others point to memory
     * inside the msg object, which is destroyed when the msg is destroyed.
     */
    if (bFreeInputstr) {
        free((void *)inputstr);
    }
    RETiRet;
}


BEGINdoAction_NoStrings
    smsg_t **ppMsg = (smsg_t **)pMsgData;
    smsg_t *pMsg = ppMsg[0];
    instanceData *pData;
    childProcessCtx_t *pChildCtx;
    CODESTARTdoAction;
    pData = pWrkrData->pData;
    pChildCtx = pWrkrData->pChildCtx;
    if (pData->bForceSingleInst) pthread_mutex_lock(&pData->mut);
    if (pChildCtx->bIsRunning == 0) {
        CHKiRet(openPipe(pData, pChildCtx));
    }

    iRet = callExtProg(pData, pChildCtx, pMsg);

finalize_it:
    if (iRet != RS_RET_OK) iRet = RS_RET_SUSPENDED;
    if (pData->bForceSingleInst) pthread_mutex_unlock(&pData->mut);
ENDdoAction


static void setInstParamDefaults(instanceData *pData) {
    pData->szBinary = NULL;
    pData->aParams = NULL;
    pData->outputFileName = NULL;
    pData->iParams = 0;
    pData->bForceSingleInst = 0;
    pData->inputProp = INPUT_MSG;
    pData->outputMode = OUTPUT_JSON;
    pData->responseTimeout = 0;
    pData->pSingleChildCtx = NULL;
}


BEGINnewActInst
    struct cnfparamvals *pvals;
    int i;
    const char *inputCStr = NULL;
    const char *outputCStr = NULL;
    CODESTARTnewActInst;
    if ((pvals = nvlstGetParams(lst, &actpblk, NULL)) == NULL) {
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    CHKiRet(createInstance(&pData));
    setInstParamDefaults(pData);

    CODE_STD_STRING_REQUESTnewActInst(1);
    for (i = 0; i < actpblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(actpblk.descr[i].name, "binary")) {
            CHKiRet(split_binary_parameters(&pData->szBinary, &pData->aParams, &pData->iParams, pvals[i].val.d.estr));
        } else if (!strcmp(actpblk.descr[i].name, "output")) {
            CHKmalloc(pData->outputFileName = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "responsetimeout")) {
            pData->responseTimeout = pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "errorfile")) {
            CHKmalloc(pData->errorFile = (uchar *)es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "forcesingleinstance")) {
            pData->bForceSingleInst = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "interface.input")) {
            inputCStr = es_str2cstr(pvals[i].val.d.estr, NULL);
            CHKmalloc(inputCStr);
            if (!strcmp(inputCStr, "msg"))
                pData->inputProp = INPUT_MSG;
            else if (!strcmp(inputCStr, "rawmsg"))
                pData->inputProp = INPUT_RAWMSG;
            else if (!strcmp(inputCStr, "fulljson"))
                pData->inputProp = INPUT_JSON;
            else {
                LogError(0, RS_RET_INVLD_INTERFACE_INPUT, "mmexternal: invalid interface.input parameter '%s'",
                         inputCStr);
                ABORT_FINALIZE(RS_RET_INVLD_INTERFACE_INPUT);
            }
        } else if (!strcmp(actpblk.descr[i].name, "interface.output")) {
            outputCStr = es_str2cstr(pvals[i].val.d.estr, NULL);
            CHKmalloc(outputCStr);
            if (!strcmp(outputCStr, "json"))
                pData->outputMode = OUTPUT_JSON;
            else if (!strcmp(outputCStr, "none"))
                pData->outputMode = OUTPUT_NONE;
            else {
                LogError(0, RS_RET_INVLD_INTERFACE_INPUT, "mmexternal: invalid interface.output parameter '%s'",
                         outputCStr);
                ABORT_FINALIZE(RS_RET_INVLD_INTERFACE_INPUT);
            }
        } else {
            DBGPRINTF("mmexternal: program error, non-handled param '%s'\n", actpblk.descr[i].name);
        }
    }
    if (pData->bForceSingleInst) {
        CHKiRet(allocChildCtx(&pData->pSingleChildCtx));
    }

    CHKiRet(OMSRsetEntry(*ppOMSR, 0, NULL, OMSR_TPL_AS_MSG));
    DBGPRINTF("mmexternal: bForceSingleInst %d\n", pData->bForceSingleInst);
    DBGPRINTF("mmexternal: interface.input '%s', mode %d\n", inputCStr == NULL ? "msg" : inputCStr, pData->inputProp);
    DBGPRINTF("mmexternal: interface.output '%s', mode %d, responseTimeout %ld\n",
              outputCStr == NULL ? "json" : outputCStr, pData->outputMode, pData->responseTimeout);
    CODE_STD_FINALIZERnewActInst;
    free((void *)inputCStr);
    free((void *)outputCStr);
    cnfparamvalsDestruct(pvals, &actpblk);
ENDnewActInst

NO_LEGACY_CONF_parseSelectorAct


    BEGINmodExit CODESTARTmodExit;
free(cs.szBinary);
cs.szBinary = NULL;
ENDmodExit


BEGINdoHUP
    CODESTARTdoHUP;
    /* reopen the error file on next use, so it can be rotated */
    pthread_mutex_lock(&pData->mutErrFile);
    if (pData->fdErrFile != -1) {
        close(pData->fdErrFile);
        pData->fdErrFile = -1;
    }
    pthread_mutex_unlock(&pData->mutErrFile);
ENDdoHUP


BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_STD_OMOD_QUERIES;
    CODEqueryEtryPt_STD_OMOD8_QUERIES;
    CODEqueryEtryPt_STD_CONF2_CNFNAME_QUERIES;
    CODEqueryEtryPt_STD_CONF2_OMOD_QUERIES;
    CODEqueryEtryPt_doHUP
ENDqueryEtryPt

BEGINmodInit()
    CODESTARTmodInit;
    INITLegCnfVars;
    *ipIFVersProvided = CURR_MOD_IF_VERSION; /* we only support the current interface specification */
    CODEmodInit_QueryRegCFSLineHdlr CODEmodInit_QueryRegCFSLineHdlr
ENDmodInit
