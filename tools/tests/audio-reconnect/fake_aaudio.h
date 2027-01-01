#ifndef FAKE_AAUDIO_H
#define FAKE_AAUDIO_H

#include <stdint.h>
#include "aaudio/AAudio.h"

#define FAKE_AAUDIO_MAX_RECORDS 64

typedef struct {
    int id;
    int live;
    int32_t state;
    int32_t rate;
    int32_t channels;
    int32_t format;
    uint64_t frames;
    uint64_t nonzero_frames;
    uint64_t sample_sum;
    float peak;
} FakeStreamRecord;

typedef struct {
    int open_attempts;
    int open_count;
    int close_count;
    int start_count;
    int stop_count;
    int live_count;
    int max_live;
    int duplicate_open;
    int double_close;
    int last_requested_rate;
    int last_requested_channels;
    int last_requested_format;
    int record_count;
    FakeStreamRecord recs[FAKE_AAUDIO_MAX_RECORDS];
} FakeAAudioSnapshot;

#ifdef __cplusplus
extern "C" {
#endif

void fake_aaudio_reset(void);
void fake_aaudio_set_actual_format(int32_t rate, int32_t channels, int32_t format);
void fake_aaudio_fail_opens(int count, aaudio_result_t code);
void fake_aaudio_fail_next_write(aaudio_result_t code);
void fake_aaudio_set_max_write_frames(int32_t max_frames);
void fake_aaudio_fail_write_after_frames(int32_t frames, aaudio_result_t code);
void fake_aaudio_stall_next_write(void);
void fake_aaudio_disconnect_current(void);
void fake_aaudio_snapshot(FakeAAudioSnapshot *out);

#ifdef __cplusplus
}
#endif

#endif /* FAKE_AAUDIO_H */
