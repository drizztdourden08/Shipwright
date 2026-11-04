#include "PageSteps.h"

namespace Archipelia {

namespace {

int sPreJoin = kStepOptions;
int sForced = 0;

} // namespace

int PreJoinStep() {
    return sPreJoin;
}

void SetPreJoinStep(int step) {
    sPreJoin = step == kStepJoin ? kStepJoin : kStepOptions;
}

void ForcePageStep(int step) {
    sForced = step;
}

int ForcedPageStep() {
    return sForced;
}

} // namespace Archipelia
