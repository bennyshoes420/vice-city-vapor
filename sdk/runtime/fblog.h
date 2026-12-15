// One writer at a time, including when an app logs from a worker thread.
#pragma once
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

static pthread_mutex_t log_lock = PTHREAD_MUTEX_INITIALIZER;
static FILE *g_f;
static int g_logsync;

static void log_open(void) {
    g_f = fopen(FB_LOG_PATH, "a");
    if (g_f) fseek(g_f, 0, SEEK_END);
}
static void log_close(void) {
    pthread_mutex_lock(&log_lock);
    if (g_f) fclose(g_f);
    g_f = NULL;
    pthread_mutex_unlock(&log_lock);
}
static void log_line(const char *fmt, va_list ap) {
    pthread_mutex_lock(&log_lock);
    if (g_f) {
        if (ftell(g_f) >= 2 * 1024 * 1024 && !rename(FB_LOG_PATH, FB_LOG_PATH ".1")) {
            FILE *next = fopen(FB_LOG_PATH, "a");
            if (next) { fclose(g_f); g_f = next; }
            else rename(FB_LOG_PATH ".1", FB_LOG_PATH);
        }
        time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
        fprintf(g_f, "%02d:%02d:%02d ", tm.tm_hour, tm.tm_min, tm.tm_sec);
        vfprintf(g_f, fmt, ap); fputc('\n', g_f); fflush(g_f);
        if (g_logsync) fsync(fileno(g_f));
    }
    pthread_mutex_unlock(&log_lock);
}
