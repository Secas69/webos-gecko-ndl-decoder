/*
 * Observation helpers of the fake NDL library (tests/fake_ndl.c).
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef WEBOS_NDL_TESTS_FAKE_NDL_H_
#define WEBOS_NDL_TESTS_FAKE_NDL_H_

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void fake_ndl_reset(void);
int fake_ndl_play_count(void);
long long fake_ndl_pts(int index);
unsigned int fake_ndl_size(int index);
int fake_ndl_refused_count(void);
int fake_ndl_unload_count(void);
int fake_ndl_quit_count(void);
int fake_ndl_threshold(void);
int fake_ndl_app_state(void);
int fake_ndl_area(int index);
const char* fake_ndl_app_id(void);
bool fake_ndl_initialized(void);
void fake_ndl_set_queue_length(int length);

#ifdef __cplusplus
}
#endif

#endif /* WEBOS_NDL_TESTS_FAKE_NDL_H_ */
