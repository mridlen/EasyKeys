/*
 * EasyKeys: stands in for upstream's tuning.h. Equal temperament, with other tunings
 * supplied by MTS-ESP, so that the Surge tuning library isn't needed.
 */

#ifndef __SYNTH_TUNING_H
#define __SYNTH_TUNING_H

#include "synth.h"
#include <memory>

namespace msfa {


class TuningState {
public:
    int32_t midinote_to_logfreq(int midinote) const {
        const int base = 50857777;  // (1 << 24) * (log(440) / log(2) - 69/12)
        const int step = (1 << 24) / 12;
        return base + step * midinote;
    }
    bool is_standard_tuning() const { return true; }
};

}  // namespace msfa

#endif
