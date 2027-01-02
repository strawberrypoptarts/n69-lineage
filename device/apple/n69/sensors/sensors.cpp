/*
 * Copyright 2026 the n69-lineage authors
 * SPDX-License-Identifier: Apache-2.0
 *
 * The iPhone SE's accelerometer and gyroscope, served by Apple's Always-On Processor (AOP)
 * and exposed through Linux's IIO (apple-aop-accel, apple-aop-gyro).
 *
 * The AOP firmware samples by itself and pushes 32-bit samples into the IIO buffer at the
 * rate written to sampling_frequency; no hrtimer trigger is involved. The axes and signs
 * are checked against Android's coordinate convention using physical poses.
 */
#define LOG_TAG "sensors-n69"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <cmath>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include <algorithm>
#include <deque>
#include <mutex>
#include <string>

#include <hardware/hardware.h>
#include <hardware/sensors.h>
#include <log/log.h>

#ifndef IIO_DIR
#define IIO_DIR "/sys/bus/iio/devices"
#define DEV_DIR "/dev"
#endif

namespace {

constexpr int kMaxHz = 100;

struct Chip {
    const char* channel;    // also how the device is found: in_accel / in_anglvel
    float scale_default;    // per LSB: 9.80665 / 65536 (accel), (pi / 180) / 65536 (gyro)
    int8_t axes[3];         // the AOP's axes on Android's: x right, y up, z out of the screen
};

// mount-matrix in arch/arm64/boot/dts/apple/s800x-iphone.dtsi:
//   aop_accel: diag(1, 1, -1)   aop_gyro: diag(1, 1, 1)
// Actual n69 samples: upright raw Y≈-g, Home-right raw X≈-g, screen-up raw Z≈-g.
// Android accelerometers report proper acceleration, so all three need negation.
// Keep the gyro transform unchanged pending a separate angular velocity test.
constexpr Chip kChips[] = {
    {"in_accel", 0.000149637f, {-1, -1, -1}},
    {"in_anglvel", 2.66315965e-7f, {1, 1, 1}},
};
constexpr int kCount = 2;

const sensor_t kSensors[kCount] = {
    {
        .name = "AOP accelerometer", .vendor = "Apple", .version = 1,
        .handle = 0, .type = SENSOR_TYPE_ACCELEROMETER,
        .maxRange = 78.5f, .resolution = 0.00015f, .power = 0.25f,
        .minDelay = 1000000 / kMaxHz, .fifoReservedEventCount = 0, .fifoMaxEventCount = 0,
        .stringType = SENSOR_STRING_TYPE_ACCELEROMETER, .requiredPermission = "",
        .maxDelay = 1000000, .flags = SENSOR_FLAG_CONTINUOUS_MODE, .reserved = {},
    },
    {
        .name = "AOP gyroscope", .vendor = "Apple", .version = 1,
        .handle = 1, .type = SENSOR_TYPE_GYROSCOPE,
        .maxRange = 34.9f, .resolution = 2.66315965e-7f, .power = 6.0f,
        .minDelay = 1000000 / kMaxHz, .fifoReservedEventCount = 0, .fifoMaxEventCount = 0,
        .stringType = SENSOR_STRING_TYPE_GYROSCOPE, .requiredPermission = "",
        .maxDelay = 1000000, .flags = SENSOR_FLAG_CONTINUOUS_MODE, .reserved = {},
    },
};

// What the kernel puts in the buffer: three 32-bit axes, 4 bytes of padding for the
// 8-byte aligned timestamp, then the time in ns (IIO_DECLARE_BUFFER_WITH_TS(s32, scan, 3)).
struct Record {
    int32_t axis[3];
    int32_t pad;
    int64_t time;
};
static_assert(sizeof(Record) == 24, "IIO record");

std::string get(const std::string& path) {
    char buf[256];
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return "";
    ssize_t n = read(fd, buf, sizeof(buf));
    close(fd);
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == ' ')) n--;
    return n > 0 ? std::string(buf, n) : "";
}

bool put(const std::string& path, const std::string& value) {
    int fd = open(path.c_str(), O_WRONLY | O_CLOEXEC);
    bool ok = fd >= 0 && write(fd, value.data(), value.size()) == (ssize_t)value.size();
    if (!ok) ALOGE("%s <- %s: %s", path.c_str(), value.c_str(), strerror(errno));
    if (fd >= 0) close(fd);
    return ok;
}

// "iio:device*" for which `test` holds, or ""
template <typename F>
std::string find(const char* prefix, F test) {
    std::string found;
    DIR* dir = opendir(IIO_DIR);
    if (!dir) return found;
    while (dirent* e = readdir(dir)) {
        if (strncmp(e->d_name, prefix, strlen(prefix))) continue;
        if (test(std::string(IIO_DIR "/") + e->d_name)) {
            found = e->d_name;
            break;
        }
    }
    closedir(dir);
    return found;
}

struct Sensor {
    std::string dir;
    int fd = -1;
    float scale = 0;
    int hz = 15;
    bool on = false;
};

struct Device {
    sensors_poll_device_1 hw;  // first: Android hands this pointer back
    std::mutex lock;
    Sensor sensor[kCount];
    std::deque<sensors_event_t> flushed;
    int wake = -1;
};

Device* dev_of(sensors_poll_device_1* d) { return reinterpret_cast<Device*>(d); }

// Finds the AOP's IIO device and sets what stays the same. False if it is not there.
bool set_up(int i, Sensor* s) {
    const Chip& chip = kChips[i];
    const std::string channel = chip.channel;
    if (s->fd >= 0) return true;
    std::string name = find("iio:device", [&](const std::string& d) {
        return !access((d + "/" + channel + "_x_raw").c_str(), F_OK);
    });
    if (name.empty()) {
        ALOGE("no %s", kSensors[i].name);
        return false;
    }
    s->dir = std::string(IIO_DIR "/") + name;
    const std::string scan = s->dir + "/scan_elements/";
    for (const char* axis : {"_x", "_y", "_z"}) {
        std::string type = get(scan + channel + axis + "_type");
        if (type != "le:s32/32>>0") {
            ALOGE("%s: unexpected format %s", kSensors[i].name, type.c_str());
            return false;
        }
    }
    // A buffer left on by a service that died would refuse the changes below
    put(s->dir + "/buffer/enable", "0");
    // The scale is shared by the type; fall back to the AOP's known constant if the
    // attribute cannot be read as a number.
    // The pinned IIO drivers use info_mask_shared_by_type, so the attribute
    // is in_accel_scale or in_anglvel_scale, not the per-axis _x_scale.
    std::string raw_scale = get(s->dir + "/" + channel + "_scale");
    if (raw_scale.empty()) raw_scale = get(s->dir + "/" + channel + "_x_scale");
    char* end = nullptr;
    s->scale = strtof(raw_scale.c_str(), &end);
    if (end == raw_scale.c_str() || *end != '\0' ||
        !std::isfinite(s->scale) || s->scale <= 0) {
        s->scale = chip.scale_default;
    }
    bool ok = put(s->dir + "/current_timestamp_clock", "boottime");  // Android's own clock
    for (const char* axis : {"_x_en", "_y_en", "_z_en"}) ok &= put(scan + channel + axis, "1");
    ok &= put(scan + "in_timestamp_en", "1");
    if (!ok) return false;
    s->fd = open((std::string(DEV_DIR "/") + name).c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (s->fd < 0) ALOGE("%s: %s", name.c_str(), strerror(errno));
    return s->fd >= 0;
}

bool stop(Sensor* s) {
    bool ok = put(s->dir + "/buffer/enable", "0");
    Record old[16];
    while (read(s->fd, old, sizeof(old)) > 0) {
    }
    return ok;
}

bool start(int i, Sensor* s) {
    (void)i;
    // The AOP firmware samples at the rate written here (1 to 100 Hz)
    if (!put(s->dir + "/sampling_frequency", std::to_string(s->hz))) return false;
    return put(s->dir + "/buffer/enable", "1");
}

int activate(sensors_poll_device_t* d, int handle, int enabled) {
    auto* dev = reinterpret_cast<Device*>(d);
    if (handle < 0 || handle >= kCount) return -EINVAL;
    std::lock_guard<std::mutex> guard(dev->lock);
    Sensor* s = &dev->sensor[handle];
    if (s->on == !!enabled) return 0;
    if (!enabled) {
        if (!stop(s)) return -EIO;
        s->on = false;
    } else {
        if (!set_up(handle, s) || !start(handle, s)) return -EIO;
        s->on = true;
    }
    const uint64_t one = 1;
    if (write(dev->wake, &one, sizeof(one)) < 0) ALOGE("wake: %s", strerror(errno));
    return 0;
}

int batch(sensors_poll_device_1* d, int handle, int, int64_t period_ns, int64_t) {
    Device* dev = dev_of(d);
    if (handle < 0 || handle >= kCount || period_ns < 0) return -EINVAL;
    // ceil(1e9 / period) without overflowing on a very large int64 period.
    const int hz = period_ns
            ? std::clamp<int64_t>(1 + 999999999LL / period_ns, 1, kMaxHz)
            : kMaxHz;
    std::lock_guard<std::mutex> guard(dev->lock);
    Sensor* s = &dev->sensor[handle];
    if (s->hz == hz) return 0;
    if (!s->on) {
        s->hz = hz;
        return 0;
    }
    if (!stop(s)) return -EIO;
    s->hz = hz;
    s->on = start(handle, s);
    const uint64_t one = 1;
    if (write(dev->wake, &one, sizeof(one)) < 0) ALOGE("wake: %s", strerror(errno));
    return s->on ? 0 : -EIO;
}

// Required by the legacy HAL ABI even though the Android 15 HIDL wrapper uses batch().
int set_delay(sensors_poll_device_t* d, int handle, int64_t period_ns) {
    return batch(reinterpret_cast<sensors_poll_device_1*>(d), handle, 0, period_ns, 0);
}

int flush(sensors_poll_device_1* d, int handle) {
    Device* dev = dev_of(d);
    if (handle < 0 || handle >= kCount) return -EINVAL;
    std::lock_guard<std::mutex> guard(dev->lock);
    if (!dev->sensor[handle].on) return -EINVAL;
    sensors_event_t e = {};
    e.version = META_DATA_VERSION;
    e.type = SENSOR_TYPE_META_DATA;
    e.meta_data.what = META_DATA_FLUSH_COMPLETE;
    e.meta_data.sensor = handle;
    dev->flushed.push_back(e);
    const uint64_t one = 1;
    if (write(dev->wake, &one, sizeof(one)) < 0) ALOGE("wake: %s", strerror(errno));
    return 0;
}

// Waits until there is at least one event
int poll_events(sensors_poll_device_t* d, sensors_event_t* out, int max) {
    auto* dev = reinterpret_cast<Device*>(d);
    if (max < 1) return -EINVAL;
    for (;;) {
        pollfd fds[1 + kCount] = {{dev->wake, POLLIN, 0}};
        {
            std::lock_guard<std::mutex> guard(dev->lock);
            for (int i = 0; i < kCount; i++) {
                const Sensor& s = dev->sensor[i];
                fds[1 + i] = {s.on ? s.fd : -1, POLLIN, 0};
            }
        }
        if (poll(fds, 1 + kCount, -1) < 0) {
            if (errno == EINTR) continue;
            return -errno;
        }
        int n = 0;
        std::lock_guard<std::mutex> guard(dev->lock);
        uint64_t count;
        if (fds[0].revents && read(dev->wake, &count, sizeof(count)) < 0) ALOGE("wake: %s", strerror(errno));
        for (int i = 0; i < kCount && n < max; i++) {
            Sensor& s = dev->sensor[i];
            if (!s.on || !fds[1 + i].revents) continue;
            Record r[16];
            ssize_t got = read(s.fd, r, sizeof(Record) * std::min(16, max - n));
            if (got < 0 && errno != EAGAIN && errno != EINTR) {
                ALOGE("%s: %s", kSensors[i].name, strerror(errno));
                s.on = false;  // or this would spin
            }
            for (int k = 0; k < got / (ssize_t)sizeof(Record); k++) {
                sensors_event_t& e = out[n++];
                memset(&e, 0, sizeof(e));
                e.version = sizeof(e);
                e.sensor = i;
                e.type = kSensors[i].type;
                e.timestamp = r[k].time;
                for (int a = 0; a < 3; a++) e.data[a] = r[k].axis[a] * s.scale * kChips[i].axes[a];
                e.acceleration.status = SENSOR_STATUS_ACCURACY_MEDIUM;
            }
        }
        // After the data: what was measured before the flush comes first
        while (n < max && !dev->flushed.empty()) {
            out[n++] = dev->flushed.front();
            dev->flushed.pop_front();
        }
        if (!dev->flushed.empty()) {
            const uint64_t one = 1;
            if (write(dev->wake, &one, sizeof(one)) < 0) ALOGE("wake: %s", strerror(errno));
        }
        if (n) return n;
    }
}

int close_device(hw_device_t* d) {
    auto* dev = reinterpret_cast<Device*>(d);
    for (Sensor& s : dev->sensor) {
        if (s.on) stop(&s);
        if (s.fd >= 0) close(s.fd);
    }
    close(dev->wake);
    delete dev;
    return 0;
}

int open_device(const hw_module_t* module, const char* name, hw_device_t** device) {
    if (strcmp(name, SENSORS_HARDWARE_POLL)) return -EINVAL;
    auto* dev = new Device();
    dev->wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (dev->wake < 0) {
        int err = -errno;
        delete dev;
        return err;
    }
    dev->hw.common.tag = HARDWARE_DEVICE_TAG;
    dev->hw.common.version = SENSORS_DEVICE_API_VERSION_1_3;
    dev->hw.common.module = const_cast<hw_module_t*>(module);
    dev->hw.common.close = close_device;
    dev->hw.activate = activate;
    dev->hw.setDelay = set_delay;
    dev->hw.batch = batch;
    dev->hw.flush = flush;
    dev->hw.poll = poll_events;
    *device = &dev->hw.common;
    return 0;
}

int get_list(sensors_module_t*, sensor_t const** list) {
    *list = kSensors;
    return kCount;
}

hw_module_methods_t methods = {.open = open_device};

}  // namespace

extern "C" __attribute__((visibility("default"))) sensors_module_t HAL_MODULE_INFO_SYM = {
    .common = {
        .tag = HARDWARE_MODULE_TAG,
        .version_major = 1,
        .version_minor = 0,
        .id = SENSORS_HARDWARE_MODULE_ID,
        .name = "iPhone SE motion sensors",
        .author = "n69-lineage",
        .methods = &methods,
    },
    .get_sensors_list = get_list,
    .set_operation_mode = nullptr,
};
