#include "timer.h"

namespace dia {

void GpuTimer::begin(const Device& device) {
    current_ = (current_ + 1) % COUNT;
    Measurement& m = measurements_[current_];
    if (!m.clock) {
        const D3D11_QUERY_DESC clock{ D3D11_QUERY_TIMESTAMP_DISJOINT, 0 }, time{ D3D11_QUERY_TIMESTAMP, 0 };
        device.device->CreateQuery(&clock, &m.clock);
        device.device->CreateQuery(&time, &m.start);
        device.device->CreateQuery(&time, &m.stop);
    }
    if (m.running) {
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock;
        UINT64 start, stop;
        if (device.context->GetData(m.stop.Get(), &stop, sizeof stop, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK
            && device.context->GetData(m.start.Get(), &start, sizeof start, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK
            && device.context->GetData(m.clock.Get(), &clock, sizeof clock, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK
            && !clock.Disjoint && stop >= start)            // some drivers let time run backwards now and then
            milliseconds_ = double(stop - start) * 1000 / double(clock.Frequency);
    }
    device.context->Begin(m.clock.Get());
    device.context->End(m.start.Get());
    m.running = true;
}

void GpuTimer::end(const Device& device) {
    Measurement& m = measurements_[current_];
    device.context->End(m.stop.Get());
    device.context->End(m.clock.Get());
}

}  // namespace dia
