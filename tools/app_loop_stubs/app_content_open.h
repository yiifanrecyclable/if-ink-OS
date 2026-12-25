#pragma once
#include <stdbool.h>

static inline bool app_book_request_open(const char *path) { (void)path; return true; }
static inline bool app_image_request_open(const char *path) { (void)path; return true; }
static inline void app_files_request_folder(int folder) { (void)folder; }
static inline bool app_book_reader_body_visible(void) { return false; }
bool app_book_reader_active(void);
static inline bool app_book_landscape_visible(void) { return false; }
const char *app_book_sleep_resume_path(void);
int app_book_flush_pending(void);

void app_book_prepare_startup_content(int64_t deadline_us);
