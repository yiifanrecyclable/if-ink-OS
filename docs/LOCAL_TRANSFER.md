# WiFi／热点管理网页 / LAN management page

在 Pico 的“WiFi／热点传输”页面启动服务后，电脑连接同一局域网，或连接 Pico 热点，使用浏览器打开设备显示的网址。页面由设备提供，不需要联网访问其他网站。保持设备停留在传输页面；退出即停止网页服务。

Start WiFi/hotspot transfer on Pico and open the displayed address from the same LAN or its hotspot. The device serves the page locally. Leaving the transfer page stops the service.

## 个性化 / Personalization

- 桌面左侧编辑首页组件 A、B 和锁屏壁纸，右侧管理 TF 卡。手机上上下排列。两个位置均可选择图文横幅、阅读记录或日历。组件种类、每日阅读目标、每周起始日和月历格的农历显示一经选择即保存。
- 图文横幅为 684 × 320，锁屏为 684 × 1216。可拖入本地图片、移动裁剪并缩放，也可在右侧目录选择现有图片。浏览器生成适配 16 阶灰度的图，保留原文件。
- 图文横幅由可独立开关的背景图和文字组成。文字位置滑块左端靠上、右端靠下，背景可在预览里拖动。滑块松手会立即请求预览，连续拖动时会合并请求。靠近底部时按实际字高限制位置，保持文字完整。
- 两个位置的图文横幅各自保存。文字最多四行，48–120 px。字体列表提供 `fonts` 中的 TTF，当前字体仍保留路径。字体无法读取或缺字时，设备会提示更换。
- 编辑停止约500ms后自动请求设备实际排版；一次只处理一个请求，过期结果不覆盖新草稿。文字、字号、行距、描边和位置均由设备同一渲染器生成，不刷新墨水屏、不保存设置；等待或失败时明确标记预览未更新，不退回浏览器替代文字。保存也重新校验完整草稿；返回首页后显示新 Banner，壁纸于下次休眠显示。
- 可从电脑选择32MiB以内的TTF字体，先放入隐藏临时区用于真实预览；按文件内容比较已有字体，已有则复用。新字体保存前提示同步至`fonts`，确认后以独立文件名写入、同步落盘并核对副本，再保存配置。取消或更换字体会清理暂存；断开网页遗留的临时字体在停止或重新进入传输服务时清理。一次最多暂存8个字体。
- 新图先以唯一名称上传，通过图片解码及排版验证后才保存配置；不覆盖当前使用的图片。取消或失败可能留下未引用新图，可从文件列表手动删除。
- 多个浏览器同时编辑时，旧快照不能覆盖新设置。若连接超时，保存结果可能尚未确认，须重新读取核实，不自动重复写入。

Assign a photo banner, reading history, or calendar to either Home slot and edit each slot separately. The reading target, first weekday and lunar labels save as soon as selected. The browser crops images and requests native banner previews after a 500 ms pause. A single in-flight request and generation checks keep the preview aligned with the current draft. Computer TTFs are staged privately for preview and installed after an explicit Save confirmation. Byte-identical installed fonts are reused. Save validates the full banner draft. Image upload precedes configuration commit and uses new filenames. Failed or cancelled edits may leave unreferenced files. After a timeout or revision conflict, reread the device settings.

## 文件管理 / Files

支持分页目录、上传、下载、新建文件夹、重命名、复制和删除。`books`、`markdown`、`fonts`、`pictures` 和两个图片子目录 `pictures/banner pic`、`pictures/wallpaper` 标有用途。固定目录本身不可改名、复制、删除或作为修改目标，目录内的文件可正常管理。老卡根目录下的 `banner pic` 保留原有素材，用户可手动删除。分类上传使用 `books`、`markdown`、`fonts`、`pictures`。网页端会保护当前横幅图片及其所在目录，删除前请先更换或关闭正在使用的背景。

Markdown 正文与附件可下载；上传或同名更新继续通过文档导入事务。受管目录的改名、复制和删除不在网页开放，请在设备内容页管理。隐藏缓存不可下载，普通下载仅作为附件发送。首版不提供在线编辑MD/TXT正文。

Browsing, uploads/downloads, folder creation, rename/copy/delete are available. The legacy `banner pic` at the card root keeps its existing files and can be deleted manually. The web manager protects active Banner resources and their parent folders. Markdown uploads keep the validated document transaction; managed directories remain write-protected and document removal stays in the device UI. Hidden caches cannot be downloaded. General downloads are non-executable attachments. Inline document editing is not included.

## 维护契约 / Maintenance contract

- `/appearance` GET 读取完整快照。POST `op=widget` 保存一个位置的一项偏好，`op=preview|banner` 按位置预览或保存图文横幅，`op=wallpaper` 保存壁纸，`op=font-match|font-release` 管理临时字体。正文上限 3071 字节。组件、横幅和壁纸请求使用当前 `revision`，组件和横幅请求也传入 `slot`（A 为 0，B 为 1）。
- `/font-stage` PUT只接受32位小写十六进制令牌命名的TTF，写入`.web-fonts`；匹配、释放与正式安装由UI任务串行处理。`font-match`按完整文件字节查重，保存不得直接持久化临时路径。
- `/banner-upload` 和 `/wallpaper-upload` 分别将编辑区生成的图片上传到 `pictures/banner pic` 和 `pictures/wallpaper`，单张上限 2 MiB。应用设置前另行验证解码和尺寸。`/image-upload` 继续用于上传普通图片，旧直接应用参数 `wallpaper=1` 仍被拒绝。
- `/file?path=...` GET只读TF内公开相对路径；分段检查隐藏/越界路径，流式发送并核对完整长度，以附件、octet-stream、nosniff输出。
- HTTP/UI单请求桥接以双引用持有任务。HTTP超时后，处理任务完成前仍保持存储busy；停止先取消pending再等待HTTP退出。排版和提交只在UI任务执行；预览不改变传输显示状态。
- 字体须核对实际加载路径和文字覆盖，不能只看`ttf_font_open`的返回码。快照保存失败尝试恢复原值，但回退失败仍可能存在，必须保留“重新读取核实”的结果表述。

The UI task owns rendering/commit through a two-reference job handoff. Timeouts retain storage admission until processing completes; stop cancels pending work before joining HTTP. Preview never alters the transfer display state. Font identity/coverage, conflict checks and explicit uncertain-result semantics must be retained.

本机开发预览：`tools/simulator/transfer_preview.py`仅绑定127.0.0.1，使用build中的隔离测试卡和真实原生排版／文档导入代码，不是实机HTTP/WiFi性能模拟。
