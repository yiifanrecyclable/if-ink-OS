/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 按书籍路径保存进度；TF双槽优先，兼容旧NVS，无UI依赖。
 * Per-path progress with SD dual slots and legacy NVS compatibility, independent of UI.
 *
 * 冻结：文件大小不同不恢复；失败返回调用方并告警，不擦除其他记录。
 * 为无 RTC 的最近阅读排序，v2 使用持久序号；v1 保留续读但排序置零。
 * Frozen: do not restore changed file sizes; report and warn on failures, never erase other records.
 * Recent ordering without an RTC uses persistent v2 sequences; v1 retains resume data with order zero.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

/// 调用方须串行化所有进度写入与遗忘；HTTP 退出并 join 后才交回阅读页。
/// Callers serialize progress writes and forget operations; HTTP stops and joins before returning to reading.

typedef struct book_progress_watch book_progress_watch_t;
/// 监视当前挂载代次内的文件变更；内存不足时返回 NULL。
/// Watch a path within the current mount epoch; return NULL on allocation failure.
book_progress_watch_t* book_progress_watch_create(const char* path);
/// HTTP 可将失效位置位；原子读取，直到注销都不复位。/ HTTP may invalidate; read atomically, never reset before destruction.
bool book_progress_watch_invalidated(const book_progress_watch_t* watch);
/// Only rebind after checking the original card and source.
void book_progress_watch_rebind(book_progress_watch_t *watch);
/// 移除并释放监视。/ Remove and free a watch.
void book_progress_watch_destroy(book_progress_watch_t* watch);
typedef struct {
    /// 文件原始字节数。/ Original file size in bytes.
    uint32_t file_size;
    /// 章节索引。/ Chapter index.
    uint16_t chapter;
    /// 章节内 UTF-8 字节偏移。/ UTF-8 byte offset within the chapter.
    uint32_t byte_off;
    /// 阅读字号。/ Reading font size.
    uint8_t px;
    /// 全书百分比。/ Whole-book percentage.
    uint8_t pct;
    /// 持久阅读顺序；保留旧字段名，v1 记录读取为 0。/ Persistent reading order; legacy field name, v1 records load as zero.
    uint32_t last_open_s;
} book_progress_t;

static inline bool book_progress_same_position(const book_progress_t *a, const book_progress_t *b) {
    return a->file_size == b->file_size && a->last_open_s == b->last_open_s &&
           a->chapter == b->chapter && a->byte_off == b->byte_off && a->px == b->px && a->pct == b->pct;
}

/// Keep the unsaved old position separately when a file was replaced. Never changes active progress.
esp_err_t book_progress_archive_conflict(const char *path, const book_progress_t *progress,
                                         uint64_t sample, int64_t modified);
/// 只隔离已知旧文件的确切记录，先归档后写墓碑。/ Archive and retire the exact known old-file record only.
esp_err_t book_progress_retire_conflict(const char *path, const book_progress_t *known,
                                       uint64_t sample, int64_t modified);

/// 校验版本、完整路径与文件大小后恢复；失败不改 out。/ Restore after version, full-path and size validation; leave out unchanged on failure.
bool book_progress_load(const char* path, uint32_t size, book_progress_t* out);

/// 遍历回调：progress 只在回调期间有效，返回 false 提前结束。
/// Visit callback: progress is valid only for the duration of the call; return false to stop early.
typedef bool (*book_progress_visit_fn)(const char* path, const book_progress_t* progress, void* ctx);
/// 枚举全部已保存进度的书籍；损坏或未知版本的记录跳过并继续，顺序不保证。
/// Enumerate every path with saved progress; skip unusable or unknown-version records and keep
/// going. Order is unspecified. Returns ESP_OK when the walk finishes, including an empty set.
esp_err_t book_progress_list(book_progress_visit_fn visit, void* ctx);
/// 保存 v2 进度，忽略输入 last_open_s 并预留持久单调序号；路径最长 287 字节，碰撞拒绝覆盖。
/// Save v2 progress, replacing input last_open_s with a reserved persistent sequence; paths up to 287 bytes, reject collision overwrites.
esp_err_t book_progress_save(const char* path, const book_progress_t* progress);
/// 保存并在成功时返回实际提交的序号。/ Save and return the committed sequence on success.
/// 重读位置先核验再替换旧记录。/ Verify the restart position before replacing active progress.
esp_err_t book_progress_restart(const char *path, const book_progress_t *progress, uint32_t *sequence_out);
esp_err_t book_progress_save_with_sequence(const char* path, const book_progress_t* progress, uint32_t* sequence_out);
/// 复制进度并更新匹配的续读入口；调用方随后清理旧路径。/ Copy progress and retarget matching resume before the caller retires the source.
esp_err_t book_progress_copy_for_move(const char *source,const char *target,uint32_t size);
/// 清除此路径的进度，不删除碰撞记录。/ Clear this path without deleting colliding records.
esp_err_t book_progress_clear(const char* path);
/// 清除此路径进度及匹配的 last；任一步失败返回错误，允许幂等重试，保留碰撞记录。
/// Forget this path's progress and matching last; return any failure, allow idempotent retries, preserve colliding records.
/// 有效路径在首次存储操作前使对应待保存监视失效，失败也不回写旧文件进度。
/// Invalidate matching pending watches before any storage operation so failures cannot restore an old file's progress.
esp_err_t book_progress_forget(const char* path);
/// 读取最后一本的路径；失败输出空串。/ Read the last book path; output an empty string on failure.
bool book_progress_last_path(char* out, size_t cap);
/// 保存最后路径；空串清除自动恢复入口。/ Save last path; empty string clears automatic restore.
esp_err_t book_progress_set_last_path(const char* path);
