#pragma once

#include "device.hpp"
#include <map>
#include <numeric>
#include <vector>

#ifndef MIN
#  define MIN(a, b) ((a) < (b) ? (a) : (b))
#endif
#ifndef MAX
#  define MAX(a, b) ((a) > (b) ? (a) : (b))
#endif

enum ev_type {
    EV_READ,
    EV_WRITE,
    EV_ERASE,
};
struct TraceEvent {
    ev_type type;
    size_t addr;
    size_t len;
    std::string printable() {
        std::string type = (this->type == EV_READ)    ? "read"
                           : (this->type == EV_WRITE) ? "write"
                                                      : "erase";
        return (type + " at addr " + std::to_string(this->addr) + ", len " +
                std::to_string(this->len));
    }
};

class Trace {
  private:
    Device &dev;

    std::vector<TraceEvent> events;
    bool record = false;

    size_t ops_read = 0, ops_write = 0, ops_erase = 0;
    size_t bytes_read = 0, bytes_write = 0, bytes_erase = 0;

    size_t smallest_read = 0, smallest_write = 0, smallest_erase = 0;
    size_t largest_read = 0, largest_write = 0, largest_erase = 0;

  public:
    Trace(Device &d) : dev(d) {
    }

    void enable() {
        record = true;
    }

    bool disable() {
        bool state = record;
        record = false;
        return state;
    }

    void restore(bool state) {
        record = state;
    }

    void reset() {
        events.clear();
        ops_read = ops_write = ops_erase = 0;
        bytes_read = bytes_write = bytes_erase = 0;
        smallest_read = smallest_write = smallest_erase = 0;
        largest_read = largest_write = largest_erase = 0;
    }

    void add_event(TraceEvent &ev) {
        if (!record) {
            return;
        }

        events.push_back(ev);
        ops_read += ev.type == EV_READ ? 1 : 0;
        ops_write += ev.type == EV_WRITE ? 1 : 0;
        ops_erase += ev.type == EV_ERASE ? 1 : 0;

        bytes_read += ev.type == EV_READ ? ev.len : 0;
        bytes_write += ev.type == EV_WRITE ? ev.len : 0;
        bytes_erase += ev.type == EV_ERASE ? ev.len : 0;

        if (ev.type == EV_READ) {
            if (smallest_read == 0) {
                smallest_read = ev.len;
            } else {
                smallest_read = MIN(smallest_read, ev.len);
            }
            largest_read = MAX(largest_read, ev.len);
        } else if (ev.type == EV_WRITE) {
            if (smallest_write == 0) {
                smallest_write = ev.len;
            } else {
                smallest_write = MIN(smallest_write, ev.len);
            }
            largest_write = MAX(largest_write, ev.len);
        } else if (ev.type == EV_ERASE) {
            if (smallest_erase == 0) {
                smallest_erase = ev.len;
            } else {
                smallest_erase = MIN(smallest_erase, ev.len);
            }
            largest_erase = MAX(largest_erase, ev.len);
        }
    }

    void dump_to_file(std::string file_name) {
    }

    void dump_to_stdout() {
        int i = 0;
        for (auto &ev : events) {
            std::string type = (ev.type == EV_READ)    ? "read"
                               : (ev.type == EV_WRITE) ? "write"
                                                       : "erase";
            printf("# ev %d: %s\n", i++, ev.printable().c_str());
        }
    }

    void summary() {
        printf("# R: ops %zu size %zu, avg %zu, smallest %zu largest %zu\n",
               ops_read, bytes_read, ops_read == 0 ? 0 : bytes_read / ops_read,
               smallest_read, largest_read);
        printf("# W: ops %zu size %zu, avg %zu, smallest %zu largest %zu\n",
               ops_write, bytes_write,
               ops_write == 0 ? 0 : bytes_write / ops_write, smallest_write,
               largest_write);
        printf("# E: ops %zu size %zu, avg %zu, smallest %zu largest %zu\n",
               ops_erase, bytes_erase,
               ops_erase == 0 ? 0 : bytes_erase / ops_erase, smallest_erase,
               largest_erase);
    }

    void print_rwe() {
        printf("%zu, %zu, %zu", bytes_read, bytes_write, bytes_erase);
    }
    size_t read_pg() {
        return bytes_read / dev.get_config().page_size;
    }
    size_t write_pg() {
        return bytes_write / dev.get_config().page_size;
    }

    double stddev(const std::vector<size_t> &v) {
        if (v.empty()) {
            return 0.0;
        }

        const double mean = std::accumulate(v.begin(), v.end(), 0.0) / v.size();

        const double sq_sum = std::accumulate(
            v.begin(), v.end(), 0.0, [mean](double acc, size_t x) {
                const double diff = static_cast<double>(x) - mean;
                return acc + diff * diff;
            });

        return std::sqrt(sq_sum / v.size());
    }

    void print_heatmap() {
        // find highest wear for intensity scaling
        std::map<size_t, size_t> sector_wear;
        for (auto &ev : events) {
            if (ev.type != EV_ERASE) {
                continue;
            }

            size_t sector_idx = ev.addr / dev.get_config().sector_size;
            sector_wear[sector_idx]++;
        }
        size_t max_wear = 0;
        size_t max_wear_sector = 0;
        std::vector<size_t> wears;
        for (auto &el : sector_wear) {
            wears.push_back(el.second);
            if (el.second > max_wear) {
                max_wear = el.second;
                max_wear_sector = el.first;
            }
        }

        printf("# max_wear %zu in sector %zu, avg %zu, stddev %f\n", max_wear,
               max_wear_sector,
               std::reduce(wears.cbegin(), wears.cend()) / wears.size(),
               stddev(wears));

        const size_t width = 64;
        printf("# +");
        for (size_t i = 0; i < width; i++) {
            printf("-");
        }
        printf("+");
        printf("\n");
        printf("# |");

        for (size_t s = 0; s < dev.get_config().num_sectors(); s++) {
            size_t scaled = log2(sector_wear[s] + 1) * 10 / log2(max_wear);
            if (scaled >= 7) {
                printf("X");
            } else if (scaled >= 5) {
                printf("x");
            } else if (scaled >= 3) {
                printf("*");
            } else if (sector_wear[s] > 0) {
                printf(".");
            } else {
                printf(" ");
            }
            if ((s + 1) % width == 0) {
                printf("|\n");
                if (s + 1 < dev.get_config().num_sectors()) {
                    printf("# |");
                }
            }
        }
        printf("# +");
        for (size_t i = 0; i < width; i++) {
            printf("-");
        }
        printf("+\n");
    }
};
