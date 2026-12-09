#pragma once

#include <atomic>

class ProgressEvent
{
private:
    ProgressEvent() {}
    std::atomic<int> _current{0};
    std::atomic<int> _max{60};
    std::atomic<double> _now{0.0};
    std::atomic<double> _total{0.0};
    std::atomic<double> _speed{0.0};
    std::atomic<long> _status_code{0};
    std::atomic<bool> _interupt{false};

public:
    ProgressEvent(const ProgressEvent&) = delete;
    ProgressEvent& operator=(const ProgressEvent&) = delete;
    ProgressEvent(ProgressEvent&&) = delete;
    ProgressEvent& operator=(ProgressEvent&&) = delete;

    static auto& instance()
    {
        static ProgressEvent event;
        return event;
    }

    void reset()
    {
        _current.store(0);
        _max.store(60);
        _now.store(0.0);
        _total.store(0.0);
        _speed.store(0.0);
        _status_code.store(0);
        _interupt.store(false);
    }

    inline void setTotalSteps(int steps) { _max.store(steps); }
    inline void setTotalCount(double total) { _total.store(total); }
    inline void setSpeed(double speed) { _speed.store(speed); }
    inline void setStep(int step) { _current.store(step); }
    inline void setStatusCode(long status_code) { _status_code.store(status_code); }
    inline void incrementStep(int increment) { _current.fetch_add(increment); }
    inline void setNow(double now) { _now.store(now); }
    inline int getStep() { return _current.load(); }
    inline double getNow() { return _now.load(); }
    inline bool finished() { return (_current.load() >= _max.load()); }
    inline int getMax() { return _max.load(); }
    inline double getTotal() { return _total.load(); }
    inline double getSpeed() { return _speed.load(); }
    inline long getStatusCode() { return _status_code.load(); }
    inline void setInterupt(bool interupt) { _interupt.store(interupt); }
    inline bool getInterupt() { return _interupt.load(); }
};
