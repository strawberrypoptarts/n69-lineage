#include "../device/apple/n69/thermal/model.h"
#include <cassert>
#include <cmath>

int main() {
    using n69thermal::Kind;
    using n69thermal::severity;
    assert(severity(Kind::Battery, 37.2f) == 0);
    assert(severity(Kind::Battery, 40.f) == 1);
    assert(severity(Kind::Battery, 45.f) == 2);
    assert(severity(Kind::Battery, 0.f) == 2);
    assert(severity(Kind::Battery, 5.f) == 1);
    assert(severity(Kind::SocCpu, 59.f) == 0);
    assert(severity(Kind::SocCpu, 60.f) == 1);
    assert(severity(Kind::SocCpu, 70.f) == 2);
    assert(severity(Kind::SocCpu, 100.f) == 6);
    assert(std::isnan(n69thermal::hot(Kind::SocOther)[1]));
}
