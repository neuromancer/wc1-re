/* A link's round trip and frame rates, as dosbox3d's LinkMonitor keeps
 * them, and the host's choice of exchange mode they decide. */
#include "net/net_internal.h"

#include <string.h>

#define NET_SPIKE_MS 150.0
#define NET_MINUTE_MS 60000.0
#define NET_GRACE_MS 5000.0

void SdlNetLinkReset(NetLink *link)
{
    memset(link, 0, sizeof(*link));
    link->rtt = -1.0;
    link->quietUntil = -1.0;
    link->aliveAt = -1.0;
}

void SdlNetLinkQuiet(NetLink *link, double now, double forMs)
{
    if (now + forMs > link->quietUntil)
        link->quietUntil = now + forMs;
}

void SdlNetLinkSent(NetLink *link, uint64_t frame, double now)
{
    link->sentNo[frame % NET_LINK_RING] = frame;
    link->sentAt[frame % NET_LINK_RING] = now;
    link->sentValid[frame % NET_LINK_RING] = 1;
}

static void NetLinkPrune(NetLink *link, double now)
{
    while (link->sampleCount > 0 &&
           link->samples[link->sampleHead].at < now - NET_MINUTE_MS) {
        link->sampleHead = (link->sampleHead + 1) % NET_LINK_SAMPLES;
        link->sampleCount--;
    }
    while (link->spikeCount > 0 && link->spikes[0] < now - NET_MINUTE_MS) {
        memmove(link->spikes, link->spikes + 1, (size_t)(link->spikeCount - 1) * sizeof(double));
        link->spikeCount--;
    }
    while (link->secondCount > 0 && link->seconds[0].at < now - NET_MINUTE_MS) {
        memmove(link->seconds, link->seconds + 1,
                (size_t)(link->secondCount - 1) * sizeof(link->seconds[0]));
        link->secondCount--;
    }
}

static double NetLinkFloor(const NetLink *link)
{
    double best = -1.0;
    int i;

    for (i = 0; i < link->sampleCount; i++) {
        double rtt = link->samples[(link->sampleHead + i) % NET_LINK_SAMPLES].rtt;

        if (best < 0 || rtt < best)
            best = rtt;
    }
    return best < 0 ? 0 : best;
}

void SdlNetLinkAcked(NetLink *link, uint64_t frame, double heldMs, double now)
{
    int at = (int)(frame % NET_LINK_RING);
    double rtt;
    int high;

    if (link->aliveAt < 0)
        link->aliveAt = now;
    /* Acks just after a fly-by are of frames sent before it. */
    if (!link->sentValid[at] || link->sentNo[at] != frame || link->sentAt[at] < link->aliveAt ||
        now < link->quietUntil)
        return;
    rtt = now - link->sentAt[at] - heldMs;
    if (rtt < 0)
        rtt = 0;
    if (link->sampleCount == NET_LINK_SAMPLES) {
        link->sampleHead = (link->sampleHead + 1) % NET_LINK_SAMPLES;
        link->sampleCount--;
    }
    link->samples[(link->sampleHead + link->sampleCount) % NET_LINK_SAMPLES].at = now;
    link->samples[(link->sampleHead + link->sampleCount) % NET_LINK_SAMPLES].rtt = rtt;
    link->sampleCount++;
    NetLinkPrune(link, now);
    link->rtt = link->rtt < 0 ? rtt : link->rtt + (rtt - link->rtt) * 0.1;
    high = rtt > NetLinkFloor(link) + NET_SPIKE_MS;
    if (high && !link->spikeOpen && link->spikeCount < NET_LINK_SPIKES)
        link->spikes[link->spikeCount++] = now;
    link->spikeOpen = high;
}

void SdlNetLinkSecond(NetLink *link, double now, int theirFps, int ourFps)
{
    if (link->quietUntil < 0)
        SdlNetLinkQuiet(link, now, NET_GRACE_MS);
    NetLinkPrune(link, now);
    if (link->secondCount == NET_LINK_SECONDS) {
        memmove(link->seconds, link->seconds + 1,
                (NET_LINK_SECONDS - 1) * sizeof(link->seconds[0]));
        link->secondCount--;
    }
    link->seconds[link->secondCount].at = now;
    link->seconds[link->secondCount].theirs = now < link->quietUntil ? -1 : theirFps;
    link->seconds[link->secondCount].ours = now < link->quietUntil ? -1 : ourFps;
    link->secondCount++;
}

/* The worst round trip of the last sinceMs. */
double SdlNetLinkCeiling(const NetLink *link, double now, double sinceMs)
{
    double worst = 0;
    int i;

    for (i = 0; i < link->sampleCount; i++) {
        int at = (link->sampleHead + i) % NET_LINK_SAMPLES;

        if (link->samples[at].at >= now - sinceMs && link->samples[at].rtt > worst)
            worst = link->samples[at].rtt;
    }
    return worst;
}

static double NetLinkFpsAverage(const NetLink *link, double now, int theirs, double sinceMs)
{
    double sum = 0;
    int count = 0;
    int i;

    for (i = 0; i < link->secondCount; i++) {
        int fps = theirs ? link->seconds[i].theirs : link->seconds[i].ours;

        if (link->seconds[i].at >= now - sinceMs && fps >= 0) {
            sum += fps;
            count++;
        }
    }
    return count ? sum / count : -1;
}

static int NetLinkSecondsUnder(const NetLink *link, double now, int theirs, int fps, double sinceMs)
{
    int count = 0;
    int i;

    for (i = 0; i < link->secondCount; i++) {
        int got = theirs ? link->seconds[i].theirs : link->seconds[i].ours;

        if (link->seconds[i].at >= now - sinceMs && got >= 0 && got < fps)
            count++;
    }
    return count;
}

/* dosbox3d's rules: high latency when the round trip or either side's
 * frame rate says the wingman cannot keep up; low again after half a
 * minute of a calm link. */
int SdlNetLinkWantsHigh(const NetLink *link, double now, int hostWaited)
{
    double theirs;
    double ours;

    if (link->rtt > 300.0)
        return 1;
    if (link->secondCount >= 10) {
        theirs = NetLinkFpsAverage(link, now, 1, 10000.0);
        ours = NetLinkFpsAverage(link, now, 0, 10000.0);
        if ((theirs >= 0 && theirs < 15) || (hostWaited && ours >= 0 && ours < 15))
            return 1;
    }
    return NetLinkSecondsUnder(link, now, 1, 10, NET_MINUTE_MS) > 1 ||
           NetLinkSecondsUnder(link, now, 0, 10, NET_MINUTE_MS) > 1;
}

int SdlNetLinkCalm(const NetLink *link, double now)
{
    return SdlNetLinkCeiling(link, now, 5000.0) < 150.0 && link->spikeCount == 0;
}
