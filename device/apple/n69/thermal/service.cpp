// SPDX-License-Identifier: Apache-2.0
// Read-only bridge from Linux's real thermal zones/cooling devices to Android.
// The kernel remains responsible for cooling and charger safety.
#include "model.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <dirent.h>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <aidl/android/hardware/thermal/BnThermal.h>
#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/strings.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

using namespace aidl::android::hardware::thermal;
using ndk::ScopedAStatus;
namespace {

constexpr char kThermalDir[] = "/sys/class/thermal/";
using n69thermal::Kind;

std::string read(const std::string& path) {
    std::string s;
    if (!android::base::ReadFileToString(path, &s)) return {};
    return android::base::Trim(s);
}

std::vector<std::string> entries(const std::string& prefix) {
    std::vector<std::string> result;
    DIR* dir = opendir(kThermalDir);
    if (!dir) return result;
    while (dirent* item = readdir(dir)) {
        std::string name = item->d_name;
        if (name.compare(0, prefix.size(), prefix) == 0)
            result.push_back(kThermalDir + name + "/");
    }
    closedir(dir);
    std::sort(result.begin(), result.end());
    return result;
}

struct Zone {
    std::string path;
    std::string name;
    TemperatureType type;
    Kind kind;
};

std::vector<Zone> zones() {
    std::vector<Zone> result;
    for (const auto& path : entries("thermal_zone")) {
        const std::string name = read(path + "type");
        if (name == "soc0-thermal" || name == "soc1-thermal")
            result.push_back({path, name, TemperatureType::CPU, Kind::SocCpu});
        else if (name == "tcc2-thermal")
            result.push_back({path, name, TemperatureType::SOC, Kind::SocOther});
        else if (name == "battery")
            result.push_back({path, name, TemperatureType::BATTERY, Kind::Battery});
    }
    return result;
}

std::vector<Temperature> temperatures() {
    std::vector<Temperature> result;
    for (const auto& z : zones()) {
        int milli = 0;
        if (!android::base::ParseInt(read(z.path + "temp"), &milli, -40000, 150000))
            continue;
        Temperature t;
        t.type = z.type;
        t.name = z.name;
        t.value = milli / 1000.f;
        t.throttlingStatus = static_cast<ThrottlingSeverity>(
            n69thermal::severity(z.kind, t.value));
        result.push_back(t);
    }
    return result;
}

std::vector<TemperatureThreshold> thresholds() {
    std::vector<TemperatureThreshold> result;
    for (const auto& z : zones()) {
        TemperatureThreshold t;
        t.type = z.type;
        t.name = z.name;
        const auto hot = n69thermal::hot(z.kind);
        const auto cold = n69thermal::cold(z.kind);
        t.hotThrottlingThresholds.assign(hot.begin(), hot.end());
        t.coldThrottlingThresholds.assign(cold.begin(), cold.end());
        result.push_back(t);
    }
    return result;
}

std::vector<CoolingDevice> coolingDevices() {
    std::vector<CoolingDevice> result;
    for (const auto& path : entries("cooling_device")) {
        const std::string name = read(path + "type");
        if (name.empty()) continue;
        int64_t state = 0;
        if (!android::base::ParseInt(read(path + "cur_state"), &state, int64_t{0})) continue;
        CoolingDevice d;
        d.name = name;
        d.type = name.find("cpufreq") != std::string::npos ? CoolingType::CPU :
                 name.find("gpu") != std::string::npos ? CoolingType::GPU : CoolingType::COMPONENT;
        d.value = state;
        // This kernel does not export power budgets for these cooling devices.
        d.powerLimitMw = -1;
        d.powerMw = -1;
        d.timeWindowMs = -1;
        result.push_back(d);
    }
    return result;
}

template <typename T, typename Type>
void filter(std::vector<T>* values, Type type) {
    values->erase(std::remove_if(values->begin(), values->end(),
                                [type](const T& v) { return v.type != type; }), values->end());
}

template <typename C, typename T>
struct Subscriber {
    std::shared_ptr<C> cb;
    std::optional<T> type;
};

template <typename C, typename T>
ScopedAStatus add(std::vector<Subscriber<C,T>>& list, const std::shared_ptr<C>& cb,
                  std::optional<T> type) {
    if (!cb) return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT, "null callback");
    for (const auto& s : list)
        if (s.cb->asBinder().get() == cb->asBinder().get())
            return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT, "already registered");
    list.push_back({cb, type});
    return ScopedAStatus::ok();
}

template <typename C, typename T>
ScopedAStatus remove(std::vector<Subscriber<C,T>>& list, const std::shared_ptr<C>& cb) {
    if (!cb) return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT, "null callback");
    auto old = list.size();
    list.erase(std::remove_if(list.begin(), list.end(), [&](const auto& s) {
        return s.cb->asBinder().get() == cb->asBinder().get();
    }), list.end());
    if (old == list.size())
        return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT, "not registered");
    return ScopedAStatus::ok();
}

class Thermal final : public BnThermal {
    using TempSubscriber = Subscriber<IThermalChangedCallback, TemperatureType>;
    using CoolSubscriber = Subscriber<ICoolingDeviceChangedCallback, CoolingType>;
  public:
    ScopedAStatus getTemperatures(std::vector<Temperature>* out) override {
        *out = temperatures();
        return ScopedAStatus::ok();
    }
    ScopedAStatus getTemperaturesWithType(TemperatureType type, std::vector<Temperature>* out) override {
        *out = temperatures(); filter(out, type); return ScopedAStatus::ok();
    }
    ScopedAStatus getTemperatureThresholds(std::vector<TemperatureThreshold>* out) override {
        *out = thresholds(); return ScopedAStatus::ok();
    }
    ScopedAStatus getTemperatureThresholdsWithType(TemperatureType type,
                                                   std::vector<TemperatureThreshold>* out) override {
        *out = thresholds(); filter(out, type); return ScopedAStatus::ok();
    }
    ScopedAStatus getCoolingDevices(std::vector<CoolingDevice>* out) override {
        *out = coolingDevices(); return ScopedAStatus::ok();
    }
    ScopedAStatus getCoolingDevicesWithType(CoolingType type, std::vector<CoolingDevice>* out) override {
        *out = coolingDevices(); filter(out, type); return ScopedAStatus::ok();
    }
    ScopedAStatus registerThermalChangedCallback(const std::shared_ptr<IThermalChangedCallback>& cb) override {
        std::lock_guard<std::mutex> l(lock_);
        return add(temp_, cb, std::optional<TemperatureType>{});
    }
    ScopedAStatus registerThermalChangedCallbackWithType(
            const std::shared_ptr<IThermalChangedCallback>& cb, TemperatureType type) override {
        std::lock_guard<std::mutex> l(lock_);
        return add(temp_, cb, std::optional<TemperatureType>{type});
    }
    ScopedAStatus unregisterThermalChangedCallback(
            const std::shared_ptr<IThermalChangedCallback>& cb) override {
        std::lock_guard<std::mutex> l(lock_); return remove(temp_, cb);
    }
    ScopedAStatus registerCoolingDeviceChangedCallbackWithType(
            const std::shared_ptr<ICoolingDeviceChangedCallback>& cb, CoolingType type) override {
        std::lock_guard<std::mutex> l(lock_);
        return add(cool_, cb, std::optional<CoolingType>{type});
    }
    ScopedAStatus unregisterCoolingDeviceChangedCallback(
            const std::shared_ptr<ICoolingDeviceChangedCallback>& cb) override {
        std::lock_guard<std::mutex> l(lock_); return remove(cool_, cb);
    }
    ScopedAStatus forecastSkinTemperature(int32_t seconds, float*) override {
        if (seconds < 0) return ScopedAStatus::fromExceptionCodeWithMessage(
            EX_ILLEGAL_ARGUMENT, "negative forecast");
        return ScopedAStatus::fromExceptionCodeWithMessage(EX_UNSUPPORTED_OPERATION, "no skin sensor");
    }

    void monitor() {
        std::map<std::string, ThrottlingSeverity> oldTemp;
        std::map<std::string, int64_t> oldCool;
        for (;;) {
            std::vector<TempSubscriber> ts;
            std::vector<CoolSubscriber> cs;
            {
                std::lock_guard<std::mutex> l(lock_);
                ts = temp_; cs = cool_;
            }
            for (const auto& t : temperatures()) {
                auto it = oldTemp.find(t.name);
                if (it != oldTemp.end() && it->second == t.throttlingStatus) continue;
                oldTemp[t.name] = t.throttlingStatus;
                for (const auto& s : ts) {
                    if (s.type && *s.type != t.type) continue;
                    if (!s.cb->notifyThrottling(t).isOk()) {
                        std::lock_guard<std::mutex> l(lock_); (void)remove(temp_, s.cb);
                    }
                }
            }
            for (const auto& d : coolingDevices()) {
                auto it = oldCool.find(d.name);
                if (it != oldCool.end() && it->second == d.value) continue;
                oldCool[d.name] = d.value;
                for (const auto& s : cs) {
                    if (s.type && *s.type != d.type) continue;
                    if (!s.cb->notifyCoolingDeviceChanged(d).isOk()) {
                        std::lock_guard<std::mutex> l(lock_); (void)remove(cool_, s.cb);
                    }
                }
            }
            std::this_thread::sleep_for(std::chrono::seconds(3));
        }
    }

  private:
    std::mutex lock_;
    std::vector<TempSubscriber> temp_;
    std::vector<CoolSubscriber> cool_;
};
} // namespace

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(2);
    auto thermal = ndk::SharedRefBase::make<Thermal>();
    const std::string instance = std::string(Thermal::descriptor) + "/default";
    CHECK_EQ(AServiceManager_addService(thermal->asBinder().get(), instance.c_str()), STATUS_OK);
    std::thread([thermal] { thermal->monitor(); }).detach();
    ABinderProcess_joinThreadPool();
    return 1;
}
