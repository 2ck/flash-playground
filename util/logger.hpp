#pragma once

#include <cstdarg>
#include <cstdint>
#include <cstdio>

inline void hexdump(const uint8_t *buf, size_t len) {
    size_t linenr = 0;
    const size_t breakafter = 32;
    for (size_t i = 0; i < len; i++) {
        printf("%.2X ", buf[i]);
        // line break after every n-th byte
        // first print out string representation
        if ((i + 1) % breakafter == 0 || (i + 1) == len) {
            size_t remainder = (i + 1) % breakafter;
            if (remainder != 0) {
                for (size_t k = 0; k < breakafter - remainder; k++) {
                    printf("   ");
                }
            }
            printf("    ");
            for (size_t j = linenr * breakafter; j <= i; j++) {
                if (buf[j] >= 0x20 && buf[j] <= 0x7e) {
                    printf("%c", buf[j]);
                } else {
                    printf(".");
                }
            }
            printf("\n");
            linenr++;
        }
    }
}

enum LogLevel {
    LOGLV_ERROR = 0,
    LOGLV_WARN = 1,
    LOGLV_INFO = 2,
    LOGLV_DEBUG = 3
};

class Logger {
  public:
    Logger() = default;

    void log(LogLevel lvl, const char *file, size_t line, const char *func,
             const char *fmt, ...) {
        FILE *target = (lvl == LOGLV_INFO) ? stdout : stderr;

        const char *tag = (lvl == LOGLV_ERROR)   ? "ERR "
                          : (lvl == LOGLV_WARN)  ? "WARN"
                          : (lvl == LOGLV_DEBUG) ? "DBG "
                                                 : "INFO";

        if (lvl == LOGLV_INFO) {
            std::fprintf(target, "# [%s]: ", tag);
        } else {
            std::fprintf(target, "# [%s] (%s:%zu:%s): ", tag, file, line, func);
        }

        va_list args;
        va_start(args, fmt);
        std::vfprintf(target, fmt, args);
        va_end(args);

        std::fprintf(target, "\n");
        std::fflush(target);
    }
};

static Logger logger;

#define DEBUG_PRINTS 0
#if DEBUG_PRINTS
#  define LOG_DEBUG(...)                                                       \
      logger.log(LOGLV_DEBUG, __FILE__, __LINE__, __FUNCTION__, __VA_ARGS__)
#else
#  define LOG_DEBUG(...) (void)0
#endif

#define LOG_INFO(...)                                                          \
    logger.log(LOGLV_INFO, __FILE__, __LINE__, __FUNCTION__, __VA_ARGS__)
#define LOG_WARN(...)                                                          \
    logger.log(LOGLV_WARN, __FILE__, __LINE__, __FUNCTION__, __VA_ARGS__)
#define LOG_ERR(...)                                                           \
    logger.log(LOGLV_ERROR, __FILE__, __LINE__, __FUNCTION__, __VA_ARGS__)

#include <sstream>

#define _ASSERT_RESULT_RET(func_str, ret, cond_str, expect, ok)                \
    std::ostringstream oss;                                                    \
    oss << "ret = " << ret << ", expect = " << expect;                         \
    if (!ok) {                                                                 \
        LOG_ERR("%s failed, %s", func_str, oss.str().c_str());                 \
        abort();                                                               \
    } else {                                                                   \
        LOG_DEBUG("%s worked, %s", func_str, oss.str().c_str());               \
    }

#define ASSERT_RESULT_RET(func, cond, expect)                                  \
    ([&] {                                                                     \
        auto ret = (func);                                                     \
        _ASSERT_RESULT_RET(#func, ret, #cond, expect, (ret cond expect));      \
        return ret;                                                            \
    }())

#define ASSERT_RESULT(func, cond, expect)                                      \
    ((void)ASSERT_RESULT_RET(func, cond, expect))
