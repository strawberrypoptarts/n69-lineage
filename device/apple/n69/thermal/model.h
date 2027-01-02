// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <array>
#include <limits>

namespace n69thermal {
enum class Kind { SocCpu, SocOther, Battery };
using Thresholds = std::array<float, 7>;
constexpr float N = std::numeric_limits<float>::quiet_NaN();
// Match the pinned kernel's S8003 passive GPU/CPU trips and battery limits.
// Never use these to change the kernel's charger or cooling controls.
constexpr Thresholds hot(Kind kind) {
    switch (kind) {
        case Kind::SocCpu: return {N, 60.f, 70.f, 80.f, 90.f, N, 100.f};
        case Kind::SocOther: return {N, N, N, 80.f, 90.f, N, 100.f};
        case Kind::Battery: return {N, 40.f, 45.f, N, N, N, N};
    }
    return {N,N,N,N,N,N,N};
}
// Battery charging is reduced below 10C and disabled at/below the lower limit.
constexpr Thresholds cold(Kind kind) {
    return kind == Kind::Battery ? Thresholds{N,10.f,0.f,N,N,N,N}
                                 : Thresholds{N,N,N,N,N,N,N};
}
constexpr int severity(Kind kind, float value) {
    auto h = hot(kind);
    auto c = cold(kind);
    int result = 0;
    for (int i = 1; i < 7; ++i) {
        // Comparisons with NaN are false for unsupported thresholds.
        if (value >= h[i] || value <= c[i]) result = i;
    }
    return result;
}
}
