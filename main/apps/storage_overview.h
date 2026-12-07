/* SPDX-License-Identifier: Apache-2.0
 * 中文：存储卡概览在文件页空闲时分批读取目录元数据。
 * English: The storage overview reads directory metadata in slices during file-page ticks.
 */
typedef enum {
    STORAGE_BOOKS, STORAGE_DOCUMENTS, STORAGE_FONTS, STORAGE_IMAGES,
    STORAGE_DICTIONARIES, STORAGE_CATEGORY_COUNT,
} storage_category_t;

enum { STORAGE_ALL = (1u << STORAGE_CATEGORY_COUNT) - 1, STORAGE_SCAN_DEPTH = 12 };

static const struct {
    const char *title, *count;
    ui_icon_t icon;
} storage_categories[] = {
    {UI_MSG("书籍"), UI_MSG("%u 本"), UI_ICON_LIBRARY_BIG},
    {UI_MSG("文档"), UI_MSG("%u 篇"), UI_ICON_FILE},
    {UI_MSG("字体"), UI_MSG("%u 个"), UI_ICON_TYPE},
    {UI_MSG("图片"), UI_MSG("%u 张"), UI_ICON_IMAGE},
    {UI_MSG("离线词典"), UI_MSG("%u 部"), UI_ICON_BOOK_A},
};

typedef struct { uint64_t bytes; unsigned files; bool incomplete; } storage_usage_t;
static struct {
    storage_usage_t usage[STORAGE_CATEGORY_COUNT];
    uint64_t total, available;
    uint32_t media, index_epoch;
    unsigned books, documents, resources;
    unsigned valid, dirty;
    bool initialized, space_pending;
} s_storage;

static struct {
    DIR *dirs[STORAGE_SCAN_DEPTH];
    size_t lengths[STORAGE_SCAN_DEPTH];
    char path[sizeof(s_dir)];
    storage_usage_t usage;
    int category;
    unsigned depth;
    bool legacy_images;
} s_storage_walk = {.category = -1};

static const char *storage_root(storage_category_t category) {
    switch (category) {
    case STORAGE_BOOKS: return app_settings_books_dir();
    case STORAGE_DOCUMENTS: return DOCUMENT_ROOT;
    case STORAGE_FONTS: return app_settings_fonts_dir();
    case STORAGE_IMAGES: return PICO_PICTURES_PATH;
    default: return DICTIONARY_DIR;
    }
}

static void storage_close_walk(void) {
    while (s_storage_walk.depth) closedir(s_storage_walk.dirs[--s_storage_walk.depth]);
    s_storage_walk.category = -1;
}

static void storage_dirty(unsigned categories) {
    if (s_storage_walk.category >= 0 && (categories & (1u << s_storage_walk.category)))
        storage_close_walk();
    s_storage.dirty |= categories;
    s_storage.space_pending = true;
}

static void storage_check_revisions(void) {
    uint32_t media = record_store_media_epoch(), index_epoch = book_index_cache_epoch();
    unsigned books = book_store_revision(), documents = document_store_revision();
    unsigned resources = standard_resource_storage_revision();
    if (!s_storage.initialized || s_storage.media != media) {
        storage_close_walk();
        s_storage.valid = 0;
        s_storage.total = s_sd.space_valid ? s_sd.filesystem_bytes : 0;
        s_storage.available = s_storage.total ? s_sd.free_bytes : 0;
        storage_dirty(STORAGE_ALL);
        s_storage.initialized = true;
    } else if (s_storage.index_epoch != index_epoch) {
        storage_dirty(STORAGE_ALL);
    } else {
        if (s_storage.books != books) storage_dirty((1u << STORAGE_BOOKS) | (1u << STORAGE_DOCUMENTS));
        if (s_storage.documents != documents) storage_dirty(1u << STORAGE_DOCUMENTS);
        if (s_storage.resources != resources)
            storage_dirty((1u << STORAGE_FONTS) | (1u << STORAGE_DICTIONARIES));
    }
    s_storage.media = media;
    s_storage.index_epoch = index_epoch;
    s_storage.books = books;
    s_storage.documents = documents;
    s_storage.resources = resources;
}

static bool storage_path_under(const char *path, const char *root) {
    size_t len = strlen(root);
    return !strncasecmp(path,root,len) && (!path[len] || path[len]=='/');
}

static bool storage_paths_overlap(const char *a, const char *b) {
    return a && b && (storage_path_under(a,b) || storage_path_under(b,a));
}

static unsigned storage_path_categories(const char *path) {
    unsigned categories = 0;
    for (unsigned i = 0; i < STORAGE_CATEGORY_COUNT; ++i)
        if (storage_paths_overlap(path, storage_root(i))) categories |= 1u << i;
    if (storage_paths_overlap(path, PICO_BANNER_LEGACY_PATH)) categories |= 1u << STORAGE_IMAGES;
    return categories;
}

static void storage_notify_changed(unsigned categories) {
    storage_check_revisions();
    book_store_notify_changed();
    // 保留现有书库通知，并让这次已知范围的更新只重扫相关分类。
    // Keep the library notification while rescanning only the known affected categories.
    if (book_store_revision() == s_storage.books + 1 && book_index_cache_epoch() == s_storage.index_epoch + 1) {
        ++s_storage.books;
        ++s_storage.index_epoch;
    }
    storage_dirty(categories);
}

static void storage_files_changed(const char *from, const char *to) {
    storage_notify_changed(storage_path_categories(from) | storage_path_categories(to));
}

static void storage_scan_open(const char *path, bool optional) {
    if (s_storage_walk.depth == STORAGE_SCAN_DEPTH) {
        s_storage_walk.usage.incomplete = true;
        return;
    }
    DIR *dir = opendir(path);
    if (!dir) {
        if (!optional || errno != ENOENT) s_storage_walk.usage.incomplete = true;
        return;
    }
    unsigned slot = s_storage_walk.depth++;
    s_storage_walk.dirs[slot] = dir;
    s_storage_walk.lengths[slot] = strlen(path);
}

static void storage_scan_root(const char *path) {
    if (strlcpy(s_storage_walk.path, path, sizeof(s_storage_walk.path)) >= sizeof(s_storage_walk.path)) {
        s_storage_walk.usage.incomplete = true;
        return;
    }
    storage_scan_open(s_storage_walk.path, true);
}

static void storage_count_file(const char *path, const char *name, uint64_t bytes) {
    const char *ext = strrchr(name,'.');
    bool count = false, attachment = false;
    switch (s_storage_walk.category) {
    case STORAGE_BOOKS: count = ext && (!strcasecmp(ext,".epub") || !strcasecmp(ext,".txt")); break;
    case STORAGE_DOCUMENTS:
        count = document_store_local_path(path);
        attachment = !count && (storage_path_under(path,DOCUMENT_ROOT "/attachments") || supported(1,name));
        break;
    case STORAGE_FONTS: count = supported(2,name); break;
    case STORAGE_IMAGES: count = supported(1,name); break;
    case STORAGE_DICTIONARIES: count = ext && !strcmp(ext,".ifdict"); break;
    }
    if (count) ++s_storage_walk.usage.files;
    if (count || attachment) s_storage_walk.usage.bytes += bytes;
}

static void storage_scan_step(void) {
    if (s_storage_walk.category < 0) {
        if (!s_storage.dirty) return;
        int category = 0;
        while (!(s_storage.dirty & (1u << category))) ++category;
        s_storage_walk.category = category;
        s_storage_walk.usage = (storage_usage_t){0};
        s_storage_walk.legacy_images = false;
        storage_scan_root(storage_root(category));
        return;
    }
    if (!s_storage_walk.depth) {
        int category = s_storage_walk.category;
        if (category == STORAGE_IMAGES && !s_storage_walk.legacy_images) {
            s_storage_walk.legacy_images = true;
            storage_scan_root(PICO_BANNER_LEGACY_PATH);
            return;
        }
        s_storage.usage[category] = s_storage_walk.usage;
        s_storage.valid |= 1u << category;
        s_storage.dirty &= ~(1u << category);
        storage_close_walk();
        return;
    }
    unsigned slot = s_storage_walk.depth - 1;
    errno = 0;
    struct dirent *entry = readdir(s_storage_walk.dirs[slot]);
    if (!entry) {
        if (errno) s_storage_walk.usage.incomplete = true;
        closedir(s_storage_walk.dirs[--s_storage_walk.depth]);
        return;
    }
    if (entry->d_name[0] == '.') return;
    size_t offset = s_storage_walk.lengths[slot];
    int len = snprintf(s_storage_walk.path + offset, sizeof(s_storage_walk.path) - offset, "/%s", entry->d_name);
    if (len < 0 || (size_t)len >= sizeof(s_storage_walk.path) - offset) {
        s_storage_walk.usage.incomplete = true;
        return;
    }
    struct stat st;
#ifdef ESP_PLATFORM
    int result = stat(s_storage_walk.path,&st);
#else
    int result = lstat(s_storage_walk.path,&st);
#endif
    if (result) {
        s_storage_walk.usage.incomplete = true;
    } else if (S_ISDIR(st.st_mode)) {
        storage_scan_open(s_storage_walk.path,false);
    } else if (S_ISREG(st.st_mode) && st.st_size >= 0) {
        storage_count_file(s_storage_walk.path,entry->d_name,(uint64_t)st.st_size);
    }
}

static EpdRect storage_row(unsigned row) {
    if (row == STORAGE_CATEGORY_COUNT) return (EpdRect){36,978,612,100};
    return (EpdRect){36,322 + (int)row * 122,612,122};
}

static void storage_size_label(char *label, size_t cap, uint64_t bytes) {
    if (bytes >= (UINT64_C(1)<<40)) ui_snprintf(label,cap,"%.1f TB",bytes/1099511627776.0);
    else if (bytes >= (UINT64_C(1)<<30)) ui_snprintf(label,cap,"%.1f GB",bytes/1073741824.0);
    else if (bytes >= (UINT64_C(1)<<20)) ui_snprintf(label,cap,"%.1f MB",bytes/1048576.0);
    else if (bytes >= (UINT64_C(1)<<10)) ui_snprintf(label,cap,"%.1f KB",bytes/1024.0);
    else ui_snprintf(label,cap,"%llu B",(unsigned long long)bytes);
}

static void storage_text(uint8_t *fb, int x, int y, int width, int role,
                         const char *label, int align, uint8_t tone) {
    int px = ui_text_fit_px(role, label, width, ui_text_effective_px(role));
    ui_text_fixed_vc_gray(fb,x,y,px,label,align,tone,15);
}

static void storage_draw_values(uint8_t *fb) {
    const bool mounted = s_sd.mounted;
    if (mounted && s_storage.total && s_storage.available <= s_storage.total) {
        char used_label[32], free_label[32];
        uint64_t used = s_storage.total - s_storage.available;
        storage_size_label(used_label,sizeof(used_label),used);
        storage_size_label(free_label,sizeof(free_label),s_storage.available);
        storage_text(fb,36,180,270,UI_TEXT_CAPTION,UI_MSG("已用"),EPD_DRAW_ALIGN_LEFT,4);
        storage_text(fb,648,180,270,UI_TEXT_CAPTION,UI_MSG("可用"),EPD_DRAW_ALIGN_RIGHT,4);
        storage_text(fb,36,224,272,UI_TEXT_TITLE,used_label,EPD_DRAW_ALIGN_LEFT,0);
        storage_text(fb,648,224,272,UI_TEXT_TITLE,free_label,EPD_DRAW_ALIGN_RIGHT,0);
        enum { TICKS = 68 };
        int filled = (int)((double)used * TICKS / s_storage.total + 0.5);
        if (used && !filled) filled = 1;
        if (s_storage.available && filled == TICKS) --filled;
        for (int i = 0; i < TICKS; ++i) {
            int x = 38 + i * 608 / (TICKS - 1);
            int width = i < filled ? 5 : 1;
            epd_fill_rect((EpdRect){x-width/2,270,width,20},i < filled ? UI_GRAY_BLACK : 0x66,fb);
        }
    } else {
        const char *message = mounted ? UI_MSG("容量未知") :
            s_scan_pending ? UI_MSG("正在读取 TF 卡") : UI_MSG("未挂载");
        storage_text(fb,342,217,612,UI_TEXT_BODY,message,EPD_DRAW_ALIGN_CENTER,4);
    }
    for (unsigned i = 0; i < STORAGE_CATEGORY_COUNT; ++i) {
        EpdRect row = storage_row(i);
        uint8_t gray = mounted ? UI_GRAY_BLACK : 0x88;
        ui_draw_icon(fb,59,row.y+61,42,storage_categories[i].icon,gray);
        storage_text(fb,105,row.y+46,315,UI_TEXT_BODY,storage_categories[i].title,EPD_DRAW_ALIGN_LEFT,gray >> 4);
        char count[48], bytes[32];
        const char *caption = mounted ? UI_MSG("正在统计") : "-";
        if (mounted && (s_storage.valid & (1u << i))) {
            storage_usage_t usage = s_storage.usage[i];
            if (usage.incomplete) caption = UI_MSG("统计未完成");
            else {
                ui_snprintf(count,sizeof(count),storage_categories[i].count,usage.files);
                caption = count;
                storage_size_label(bytes,sizeof(bytes),usage.bytes);
                storage_text(fb,598,row.y+61,164,UI_TEXT_CAPTION,bytes,EPD_DRAW_ALIGN_RIGHT,0);
            }
        }
        storage_text(fb,105,row.y+85,315,UI_TEXT_CAPTION,caption,EPD_DRAW_ALIGN_LEFT,4);
        ui_draw_icon(fb,632,row.y+61,28,UI_ICON_CHEVRON_RIGHT,0x55);
        ui_hairline(fb,row.y+row.height-1,36,612,UI_GRAY_ITEM_LINE);
    }
}

static void storage_draw(uint8_t *fb) {
    ui_nav_subpage_header(fb,UI_MSG("存储卡管理"),ui_text_effective_px(UI_TEXT_TITLE));
    storage_draw_values(fb);
    EpdRect row = storage_row(STORAGE_CATEGORY_COUNT);
    ui_draw_icon(fb,59,row.y+row.height/2,42,UI_ICON_FOLDER_OPEN,s_sd.mounted ? UI_GRAY_BLACK : 0x88);
    storage_text(fb,105,row.y+row.height/2,470,UI_TEXT_BODY,UI_MSG("浏览全部文件"),EPD_DRAW_ALIGN_LEFT,s_sd.mounted ? 0 : 8);
    ui_draw_icon(fb,632,row.y+row.height/2,28,UI_ICON_CHEVRON_RIGHT,0x55);
}

static app_redraw_t storage_tick(app_ctx_t *ctx) {
    if (!s_sd.mounted) return APP_REDRAW_NONE;
    storage_check_revisions();
    if (!s_storage.space_pending) return APP_REDRAW_NONE;
    // 限制一轮目录读取，刷新前可随时离开概览。/ Bound each read slice so navigation can interrupt the overview.
    int64_t deadline = esp_timer_get_time() + 4000;
    for (unsigned i = 0; s_storage.dirty && i < 24 && esp_timer_get_time() < deadline; ++i)
        storage_scan_step();
    if (s_storage.dirty) return APP_REDRAW_NONE;
    if (read_pico_sd_read_space(&s_storage.total,&s_storage.available) != ESP_OK) s_storage.total = 0;
    s_storage.space_pending = false;
    s_status_area = (EpdRect){0,150,UI_LOCK_WIDTH,818};
    epd_fill_rect(s_status_area,UI_GRAY_WHITE,ctx->fb);
    storage_draw_values(ctx->fb);
    return APP_REDRAW_AREA;
}
