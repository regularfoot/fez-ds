#pragma once
#if defined(FEZ_DSI) && defined(__cplusplus)
namespace village {
// Use the same free-running timer as Rate. An interval is always
// shorter than a timer wrap. Idle frames do not arm the probes.
struct FrameTime {
    unsigned lower,lcd,gpu;
    bool active;
    static unsigned now(){return IO16(0x0400010c);}
};
inline FrameTime elapsedFrame;
struct Interval {
    unsigned& total;
    unsigned start;
    explicit Interval(unsigned& counter):total(counter),start(elapsedFrame.active?FrameTime::now():0){}
    ~Interval(){if(elapsedFrame.active)total+=(FrameTime::now()-start)&65535;}
};
}
#endif
