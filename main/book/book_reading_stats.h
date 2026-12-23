/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：记录实际阅读时长和翻页。
 * English: Record actual reading time and turns.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t book_reading_record(uint32_t seconds, uint32_t turns);
/// 当前时区下的日序号；时钟无效时为零。/ Current local day number, or zero without a valid clock.
uint32_t book_reading_local_day(void);
/// 近 30 天（最早到今天）的实测阅读秒数；时钟无效时返回 false 且清零。
/// Measured seconds for the last 30 days, oldest to today; false and zeroed without a valid clock.
/// end_day 可为空；否则接收与统计同一快照的本地日序号。
/// Optional end_day receives the history snapshot's local day number.
bool book_reading_recent_days(uint32_t seconds[30], uint32_t *end_day);
/// 把NVS中的近期记录幂等归档到TF卡，任一非空日保存失败返回false。/ Idempotently archive recent NVS days to TF; false if any nonempty day fails.
bool book_reading_archive_days(void);
