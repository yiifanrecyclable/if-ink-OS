# 版本变更 / Changelog


按日期和作者简述对用户可见的功能变化；详细实现历史见 Git。使用方法见 [README](../README.zh-CN.md)。
User-visible changes by date and author; Git retains implementation history. See [README](../README.md) for usage.

## 0.2.10 Beta 5 / 2026-12-26

- 修复首页图文横幅的文字编辑画面。输入、清空和切换键盘时，屏幕会同步更新。
- 修复设置页切换分组或翻页后，屏幕仍显示旧列表、点按却打开新选项的问题。坚果云设置只响应可见行内的点按。
- 修复上传结束时恰逢网络地址更新，传书页二维码仍显示旧地址的问题。
- 首页的两个自定义组件始终显示通栏底线。锁屏设置分为系统锁屏和阅读锁屏，分别支持固定图和轮播。
- 从阅读深睡唤醒时，在显示续读页前预载首页和内容首屏所需的资料。
- 首次装机引导统一 Logo 和底部翻页，新增四类 TF 卡目录图示及坚果云、OneDrive 指引。结束画面显示「海内存知己，天涯若比邻」。

## 0.2.10 Beta 4 / 2026-12-25

- 首页组件 A 和 B 可独立选择图文横幅、阅读打卡或日历。日历支持切换周起始日和农历显示。
- 图文横幅编辑可实时预览，支持分页选择背景、调节文字。背景图可从 `pictures/banner pic` 读取，支持 3:2 至 3:1 的图片并自动居中裁剪。WiFi 传输网页也可配置两个首页组件。
- 阅读打卡目标改用底部操作卡设置，可在 30 至 180 分钟之间每 10 分钟调节。
- 更新系统四档字体的标题、正文及注释字号。首次安装和在线升级后的准备页提前加载首页及内容页的图书、文档首屏。

## 0.2.10 Beta 3 / 2026-12-24

- 首页横幅和打卡区均为 320 像素高。星期和打卡方格整体居中，格子横纵间距一致。最近阅读的封面、书名和进度在左栏整体居中。
- 在线升级首次重启和首次装机引导结束时显示同一张准备页，展示当前版本号。等待期间优先准备首页内容，并按预算预载已有索引的书架首屏封面。
- 书籍优先采用可用的 EPUB 标题和已缓存的作者，清理可识别的附加说明。标题不可靠时用文件名。图书列表增加浅色分割线和文件格式。
- 阅读记录采用粗细短竖线表示每日阅读量。全局底部翻页箭头向内移并加粗。开发预览可独立演练首次装机全流程。

## 0.2.10 Beta 2 / 2026-12-23

- 书籍前导页使用按显示尺寸缓存的大封面，改善清晰度并减少重复解码。阅读进度改用存储卡管理页同款的粗细短竖线。英文版按钮简写为 Back、Continue、Restart。
- 内容页沿用标准标题栏的通长深色分割线，并调整图书、文档切换的位置。英文系统下，阅读摘录应用显示为 Excerpts。
- 存储卡管理的「浏览全部文件」为离线词典和阅读摘录目录增加用途说明。首次安装时，时区设置后会显示 TF 卡文件夹指南，介绍书籍、文档、字体、词典、图片和摘录各放在哪里。

## 0.2.10 Beta 1 / 2026-12-23

- 首页和内容页打开书籍会先显示前导页，可查看封面、阅读时长、进度、书签及摘录数。单本阅读时长从本版开始记录。确认从头阅读后保留书签、摘录和阅读时长。
- 应用页可长按图标调整位置，支持同页移动及跨页移动，并保存排列顺序。
- 「日期与时间」支持按地区选择城市时区及设置固定 UTC 偏移。联网对时和手动设置并排显示。状态栏日期默认隐藏，可选择四种日期格式。
- 完整安装后的引导增加语言与时区确认。默认时区为北京 UTC+08:00，可在开始联网前更改。
- 修复首页和书架封面的圆角描边断点。首页最近阅读的书名下方直接显示居中的进度百分比。

## 0.2.9 正式版 / 2026-12-22

- 新增蓝牙翻页器支持。双键默认对应实体 KEY1 和 KEY3，可逐键自定义翻页或打开阅读面板，已连接时在状态栏显示蓝牙图标。Free2-M 已在 5t 真机验证可翻页。
- 新增阅读摘录。长按正文可摘录整句或整段，编辑保留首次摘录日期。每本书按原文顺序保存为 TF 卡上的 Markdown，应用页可集中浏览和管理。
- 新增按阅读字体保存的「稍细、原始、稍粗」三档字重，支持实时预览。图书页可切换列表与封面宫格，列表显示 EPUB 作者。
- 新增透明书封，内置「动物书封」。浅睡唤醒回到原界面，深睡根据睡前状态续读或回到首页。
- 改善阅读状态栏时间与电量更新、书架缩略图和中灰封面刷新。部分封面切换后仍可能有残影。
- 联网功能可复用当前 Wi-Fi 在后台校时。标准字库下载支持同一次任务中断后续传。

## 0.2.9 Beta 2 / 2026-12-18

- 书籍和 Markdown 的「文字」面板统一为五个区块。阅读字重提供「稍细、原始、稍粗」三档，按实际使用的字体单独保存，调整后可立即预览。
- 新建摘录归档以「摘录·书名」命名。长按已有摘录可调整范围，在同段落长按选区外的词可快速扩选。编辑保留首次摘录日期，每本书的摘录按原文位置排序。
- 浅睡唤醒回到睡前的界面。深睡唤醒时，普通书籍和 Markdown 文档在原阅读位置续读，其他页面回到首页。返回首页时，利用「启动中」画面提前准备横幅和最近阅读。
- 新增透明书封。锁屏时保留浅灰正文和插图，隐藏阅读工具栏，再叠加透明 PNG。TF 卡挂载后会自动准备 `pictures/reading covers` 及「动物书封」。在「设置 → 锁屏壁纸 → 透明书封」中可预览和选用。

## 0.2.9 Beta 1 / 2026-12-17

- 新增阅读摘录。长按正文后可摘录整句或整段，调整选区时会跟随边界翻页。已保存的正文带深色虚线。
- 原书控制面板可浏览、展开、删除摘录或跳转原文。展开的正文两端对齐。
- 应用页可集中搜索、排序、置顶和删除摘录文档。每本书的摘录以 Markdown 保存在 TF 卡 `excerpts/` 目录。删除原书会保留摘录，删除最后一条摘录会移除对应文档。
- 摘录文档按章节和章内编号组织。目录独立编号，收藏日期单独显示。摘录阅读可独立设置字体、三种字号和版式。
- 书架按四宫格和九宫格的实际显示尺寸生成封面，改善缩略图清晰度。移除阅读票根。
- 坚果云与 OneDrive 统一文件夹选择体验，完善目录上限提示和进度条局部刷新。更新 OneDrive 线框图标。

## 0.2.8 / 2026-12-15

- 全新安装首次开机可选择语言、连接 WiFi，并安装标准字库及拼音词库。英文界面只提供标准字库。可以跳过联网和下载，已安装用户升级后直接进入系统。
- 应用页新增 OneDrive。支持微软个人账户授权、选择拉取目录和按文件类型自动入库。
- 改善 EPUB 章首排版和目录跳转。保留书内层级，识别到的章节另起一页，兼容旧版 EPUB 的对齐标记。横屏切换会恢复上一次的分栏设置。
- 加强换卡、同路径换书及文件缺失时的阅读进度保护。改进 OTA 启动确认及水波纹刷新失败后的画面恢复。
- 更新固件信息和「反馈与支持」页，加入小红书反馈码与保护壳线稿。睡眠唤醒提示改为两行。
- 更新 IF简明中文词典的单字多音，并切换设备内下载地址。资源包也提供同名词典，可复制到 TF 卡的 dictionaries 目录。

## 0.2.8 Beta 11 / 2026-12-12

- 加强 TF 卡交接和同路径文件替换时的进度保护。确认旧文件已被替换后，先归档对应的旧进度，再从正常续读中移除。电源操作、USB 读卡和升级前检查待写数据。
- 修复横竖屏水波纹连续刷新失败后的画面恢复。新固件会回读 OTA 启动槽确认结果，并在确认失败时提示。
- 改善 EPUB 目录跳转和章首排版。识别到的章节另起一页，兼容旧版 EPUB 的对齐标记，目录中的子章节可按大章节展开。
- 随资源包提供更新后的 IF简明中文词典，补全 CC-CEDICT 提供的单字读音。阅读查词与词典应用支持长拼音换行。已有词典可手动替换 TF 卡中的同名文件。
- 固件信息页更新功能介绍，中文横幅编辑页的标题改为「横幅编辑」。

## 0.2.8 Beta 5 / 2026-12-09

- 应用页新增独立的 OneDrive。使用个人 Microsoft 账户授权并选择目录后，可以勾选所需文件下载。书籍、文档、图片和字体自动分类入库。
- OneDrive 图标使用原图等比转换的灰度标志。设备支持个人 OneDrive 下载域名和较长的临时签名链接，并会重试暂时失败的连接。
- 书籍切回横屏时恢复上一次的单栏或双栏设置。

## 0.2.8 Beta 2 / 2026-12-07

- 书架换页和离开书架时会针对旧封面区域刷新，减轻封面轮廓和应用页网格线变淡的问题。
- 修复横屏常规阅读中底部章节名和进度文字被裁掉的问题。文字分列在进度条两侧，长章节名截断显示。
- 修复阅读状态栏时间末位偶发重叠，移除重复的书签提示。章首章节名使用当前阅读正文字号。书籍快捷手势新增横竖屏切换。
- 文档阅读显示「全文」进度和「退出文档」。存储卡概览统一系统字号，简化词典说明和底部列表分割线。
- 「保存与恢复」分为保存、恢复、重置。配置备份包含 WiFi 和坚果云配置，恢复时保留现有阅读进度和每日阅读统计。恢复出厂设置会清除设备内的设置，再重新启动。

## 0.2.8 Beta 1 / 2026-12-04

- 存储卡管理新增概览。顶部用粗细刻度区分已用和可用容量，书籍、文档、字体、图片和离线词典显示数量与体积，支持直达目录。文档附件计入体积。
- 书架支持 EPUB 2 标记的封面页，旧的自动封面缓存会重新核对。
- 横竖屏常规阅读布局的进度条、章节名和页码整体下移 20 像素，增加正文排版空间。
- 改进首页切回书架时深色封面的局部刷新，减轻上一页文字的残影。调整数字拼豆图标。
- 改进章节题头、查词释义与中式标点换行。

## 0.2.7 Beta 5 / 2026-12-02

- 新增离线词典和独立查词应用。EPUB、TXT 和 Markdown 横排阅读可长按查词，支持调整选词范围、切换词典、翻阅长释义。
- 提供四本可下载词典。下载页显示中文名称、语向和体积，下载时逐本显示进度，可分别选择中英文默认词典。也支持将自制词典放进 TF 卡使用。
- 新增中英输入法词库。中文支持全拼词组，英文支持单词补全，两项可单独关闭。设置页显示已安装和在线版本，更新通过校验后替换旧词库。
- 改善越南文 EPUB 的排版兼容性，调整文件传输页面和存储卡目录说明。旧版横幅目录可由用户手动删除。

## 0.2.7 Beta 2 / 2026-11-30

- 书签上限提高到 96 条。升级时保留旧书签，首次增删时使用新版格式。
- EPUB 目录可展开检测到的子章节。调整目录行数和编号间距。
- 改善中英混排时连续右标点的换行，并增加越南语书籍的阅读字体支持。
- 横幅与默认壁纸目录分别设为 `pictures/banner pic` 和 `pictures/wallpaper`，同时兼容旧目录。
- 改进底部导航栏刷新，调整应用图标，锁屏缺少可用图片时显示文字兜底。

## 0.2.7 Beta 1 / 2026-11-27

- 设置首页采用「个性化与连接」「系统与设备」两组，默认显示前者。标准标题栏右端显示版本号，列表可分页。/ Organize Settings into two paged groups and show the firmware version at the right of the header.
- 全局键盘加宽至左右各留 12 像素，横纵键缝统一为 6 像素。/ Widen the shared keyboard to 12 px side margins with 6 px gaps in both directions.
- 应用页改为铺满屏宽的分页九宫格，使用大图标和居中名称。坚果云应用图标采用官方图形的 16 阶灰度版本。/ Use a full-width paged app grid, with larger icons and the official Nutstore emblem converted to 16-level grayscale.
- 「文件传输」集中提供 WiFi、热点、USB 读卡。结束 USB 读卡会等待 TF 卡重新挂载，再回到方式列表。/ Offer WiFi, hotspot and USB storage under File Transfer. Ending USB storage waits for the card remount before returning to the picker.

## 0.2.6 / 2026-11-27

- 优先保留 EPUB 自带目录条目，目录首页增加「00 封面/首页」，竖屏目录采用更紧凑的行距。修复书内目录跳转误入注释模式、阅读进度不随章节更新。/ Preserve authored EPUB navigation, add Cover / First page as the first entry, and fit more entries in portrait. In-book chapter links update reading progress normally.
- 首次设置支持联网下载并校验标准思源黑体，保存到 TF 卡。系统文字页提供手动安装和字体列表翻页。/ Download and verify the standard font during initial setup or from the paged System text settings.
- 包含本系列 Beta 的英文阅读排版、EPUB 插图与统一子页面标题栏改进。/ Includes this series' English reader typography, EPUB illustration support and unified subpage headers.

## 0.2.6 Beta 3 / 2026-11-26

- 统一子页面标题栏，收窄关闭按钮的触控范围；存储卡管理页将路径和文件数移到分割线下方；忘记 Wi-Fi 改为页面底部二次确认。/ Unify subpage headers, narrow the close-button hit area, move storage-card path and file count below the divider, and place Forget Wi-Fi confirmation at the bottom of the page.
- 修复 EPUB 内置目录项被误判为注释、导致阅读进度不更新。/ Fix built-in EPUB navigation entries being mistaken for comments and preventing reading progress updates.
- 移除旧导入页及两个闲置的批量操作页；批量操作继续由存储卡管理提供，图片列表保留。/ Remove the legacy import page and two unused batch pages; batch operations remain in Storage Card Management and the image list stays available.

## 0.2.6 Beta 2 / 2026-11-23

- EPUB 封面的独立中文标签不再污染后续英文正文识别。/ Isolate Chinese EPUB cover labels from English prose detection in subsequent content.
- 横竖屏文字页与选字体标题统一排版。/ Unify typography on portrait and landscape text pages and font-selection headers.
- 灰度 JPEG 插图使用当前固件的软件解码路径。/ Decode grayscale JPEG illustrations through the firmware's current software decoder.

## 0.2.6 Beta 1 / 2026-11-23

- 系统字体须支持中英文；纯英文字体可用于纯英文阅读。/ System fonts must support Chinese and English; Latin-only faces remain available for English reading.

- EPUB 横屏双栏支持段间小插图，按栏宽等比排版。/ Small EPUB illustrations flow between paragraphs in landscape two-column reading.

- 纯英文书籍和文档的正文默认按词间空格两端对齐。/ Justify English book and document paragraphs at word spaces by default.

- EPUB 阅读支持 GIF 插图，动图显示首帧。/ EPUB reading displays GIF illustrations using their first frame.

- 在线升级优先从国内镜像读取签名清单及下载固件，镜像不可用时回退 GitHub。/ Online updates prefer the signed domestic mirror and fall back to GitHub when the mirror is unavailable.
- EPUB 正文与注释可双向跳转，底栏按起点显示「返回正文」或「返回注释」。/ Follow EPUB notes in either direction and return to the starting position using Back to text or Back to note.
- EPUB 图片角标保留在段落内，有编号时显示小号数字，无编号时显示圆形「注」标记，支持双向跳转。/ EPUB note icons stay inline as small numbers or a circular note badge and support two-way navigation.
- EPUB 同文件内边界明确的短注释可在阅读页底部卡片展开。卡片按实际排版限制在半屏内，横屏在左侧显示标题和角标。/ Short EPUB notes with clear boundaries in the same file open in a bottom card sized by layout up to half the screen, with the title and marker in a left column in landscape.

- 系统列表用左右实体键翻页。中键短按退回上一层，长按直达首页。/ Side keys page through system lists. Tap the middle key to go back one level, or hold it to go Home.

- 图书横屏支持三种版式、随持握方向自动转向及跟随实体键侧的翻页热区。阅读控制面板靠实体键显示，目录等子页在另一侧按页浏览。/ Landscape books have three reading layouts, automatic orientation and tap zones that follow the hardware keys. Reader controls stay beside the hardware keys, with paged subpanels on the opposite side.
- 横屏签名和书名以中央短线分隔，普通全屏和沉浸全屏收紧底部留白，横屏阅读随持握方向转向。/ Center the signature and title around a divider, reclaim bottom space in fullscreen and immersive reading, and follow the device orientation during landscape reading.
- 图书版式设置将排版方向、屏幕方向与栏数排成两行，当前选项用黑字显示。/ Book layout settings show text direction, screen orientation, and column count in two rows, with the active choices shown in black.

- 横屏水波纹改用逐行扫描，含插图的翻页改用灰阶差分，减少整屏闪烁。/ Landscape ripple turns scan by line, and illustrated turns use grayscale differences to reduce full-screen flashing.

- 书籍和 Markdown 的正文字号上限提高至 100 px。/ Raise the book and Markdown body size limit to 100 px.
- 阅读字体列表直接显示 TF 卡上的字体。修复字体加载失败后可能反复重试并触发全刷的问题。/ List TF card faces directly in the reader. A font load failure no longer repeatedly requests a full refresh.
- 系统文字和阅读字体列表用各自的字体显示名称。当前页在空闲时生成预览，缺字时沿用列表字体。/ System and reader font lists show names in their own faces. Visible previews are prepared on idle, with a fallback for missing glyphs.

## 0.2.5 / 2026-11-20

- 在线升级优先检查国内签名镜像，国内线路不可用时回退 GitHub。/ Prefer the signed domestic OTA mirror and fall back to GitHub when unavailable.
- 在线升级页新增自愿装机统计。开启后检查更新发送安装随机编号和当前固件版本，可随时关闭。/ Optional update statistics share the installation ID and current version only with explicit consent.

## 0.2.5 beta 1 / 2026-11-19

- 首页先显示基础界面，再分段补齐最近阅读、Banner 和封面。书架复用卡上的索引和已有封面，批量处理新增封面，并在需要操作图书时校验数据。/ Home shows the basic page first, then fills in recent reading, the Banner, and the cover in stages. Reuse card indexes and existing covers, batch new covers, and validate books before making changes.
- 缓存 Banner 缩略图和字体名称预览，减少重复加载。/ Cache Banner thumbnails and font-name previews to reduce repeated loading.
- 在线升级同时显示稳定和 Beta 通道的检查结果。点选通道后仍需确认安装。/ See both Stable and Beta offers at once, select either channel, and confirm installation separately.
- 修复 EPUB 正文与注释往返的定位，支持跳到书目中未列入阅读顺序的 XHTML 注释。修复 0.2.3 EPUB 进度与书签的位置换算。早期 0.2.4 Beta 保存的部分位置仍可能偏移。/ Fix return positions for reciprocal EPUB notes and support note targets in manifest XHTML outside the spine. Fix EPUB progress and bookmark migration from 0.2.3. Some positions saved by early 0.2.4 Beta builds may still shift.

## 0.2.4 beta 1 / 2026-11-17

- EPUB 注释支持正文与注释双向跳转，底栏根据当前位置提供返回正文或返回注释。/ EPUB notes support navigation in both directions, with contextual return to the text or note.
- EPUB 正文内的注释标记保持行内显示；带编号时显示数字角标，无编号时显示圆形标记。短注释可在阅读页底部卡片查看，卡片适配竖屏与横屏排版。/ Keep EPUB note markers inline as numbered or circular badges. Short notes open in a bottom card sized for portrait and landscape layouts.
- 图书版式设置改为两行宽松布局，排版方向、屏幕方向和栏数选项清晰分组。/ Arrange book layout choices in two spacious rows for text direction, screen orientation, and column count.

## 0.2.3 beta 2 / 2026-11-15

- 修正横屏转向颠倒。横屏阅读中自动跟随持握方向，手指离开后再应用转向。 / Fix reversed landscape orientation. Follow the device during landscape reading and defer rotation until touch is released.

## 0.2.3 beta 1 / 2026-11-14

- 系统列表用左右实体键翻页。中键短按退回上一层，长按直达首页。/ Side keys page through system lists. Tap the middle key to go back one level, or hold it to go Home.

- 图书横屏支持三种版式、随持握方向自动转向及跟随实体键侧的翻页热区。阅读控制面板靠实体键显示，目录等子页在另一侧按页浏览。/ Landscape books have three reading layouts, automatic orientation and tap zones that follow the hardware keys. Reader controls stay beside the hardware keys, with paged subpanels on the opposite side.
- 横屏签名和书名以中央短线分隔，普通全屏和沉浸全屏收紧底部留白，打开横屏控制面板时按需检测持握方向。/ Center the signature and title around a divider, reclaim bottom space in fullscreen and immersive reading, and check landscape orientation on opening the controls.

- 横屏水波纹改用逐行扫描，含插图的翻页改用灰阶差分，减少整屏闪烁。/ Landscape ripple turns scan by line, and illustrated turns use grayscale differences to reduce full-screen flashing.

- 书籍和 Markdown 的正文字号上限提高至 100 px。/ Raise the book and Markdown body size limit to 100 px.
- 阅读字体列表直接显示 TF 卡上的字体。修复字体加载失败后可能反复重试并触发全刷的问题。/ List TF card faces directly in the reader. A font load failure no longer repeatedly requests a full refresh.
- 系统文字和阅读字体列表用各自的字体显示名称。当前页在空闲时生成预览，缺字时沿用列表字体。/ System and reader font lists show names in their own faces. Visible previews are prepared on idle, with a fallback for missing glyphs.

## 0.2.2 beta 3 / 2026-11-09

- 文档列表按摘要加载，需要重查时先切到文档页显示「加载中」。点开单篇时校验正文和插图，坚果云同步单篇后按变更路径更新缓存。/ Load document summaries first and show “Loading” on the Documents tab before a directory scan. Opening a document validates its text and images. A single Nutstore import updates its cached entry.
- 常规阅读进度条下移，两端说明文字和状态栏签名同字号。普通全屏和沉浸全屏进度条上移。/ Lower the progress bar in regular layout and match the footer text to the status signature size. Raise the bar in both fullscreen layouts.
- 常规阅读标题使用对应的书籍或文档阅读字体，标题栏下方加深分界线并贯穿屏宽，左上返回键改为 ×。/ Use the active book or document reading font for the title, darken the edge-to-edge separator, and use × to return from regular layout.

## 0.2.2 beta 2 / 2026-11-08

- 图书与文档之间切换时复用同一张 TF 卡上未变化的文档清单。阅读返回时更新刚读文档的进度和排序。/ Reuse the unchanged document list when switching tabs, and refresh only the document just read on return.
- 内容页搜索和排序使用无框图标。排序改用底部卡片，选择后立即保存并生效。/ Use borderless Content icons and a bottom sort card that applies choices immediately.
- 存储卡管理的书籍与文档目录常驻操作按钮，与页码并排，按勾选数量打开单项或批量操作。/ Keep a fixed-width action button beside the page number in book and document folders.
- 修复部分按钮两侧的叉框，以及字体预览笔画边缘发虚。/ Fix stray boxes beside some labels and incorrect antialiasing in font previews.
- 在线升级识别本地测试版本号，允许用户确认安装所选通道提供的较早版本。/ Recognize local test versions and allow confirmed installation of an earlier version offered by the selected channel.

## 0.2.2 beta 1 / 2026-11-08

- 存储卡管理的 books 与 markdown 目录及其子目录共用跨页勾选和批量移动、删除。长按仍打开单文件操作。Markdown 在本机目录树内移动时保留共享插图与阅读记录，云端仍按根目录文件名入库。/ Select books or Markdown files across pages in Storage for batch moves and deletes. Long-press for single-file actions. Local Markdown moves retain shared images and reading records, and cloud imports still use root filenames.
- 存储卡管理中点按字体先预览，滑块只改变预览字号，系统、书籍和文档字体可独立设置。移动或删除在用字体前会提示，完成后相关字体恢复默认。文件页左上统一使用 ×。/ Preview fonts in Storage and set the system, book and document faces independently. The slider changes only the sample. Moving or deleting a font in use prompts for confirmation and resets the affected choices. Storage pages use a common close icon.
- 书架和文档列表的长按详情使用与存储卡管理一致的底部操作卡，可重命名显示名称、置顶、删除和清除阅读进度。/ Long-press a book or document for the shared bottom action card with display-name editing, pinning, deletion, and progress clearing.
- 内容页提供搜索与排序图标。点搜索关键词旁的 × 即可恢复完整清单；批量操作集中在存储卡管理。/ Use search and sort icons on Content. Tap the query chip’s × to restore the full list. Bulk actions are in Storage.
- 中文拼音单字候选按读音字频排列，生僻字仍可翻页。/ Rank single-character Pinyin input candidates by frequency for each reading while retaining rare characters on later pages.
- Markdown 阅读保留正文中的单次换行；空行分段并应用阅读设置中的段间距。/ Preserve single line breaks in Markdown prose and apply the reader's paragraph spacing at blank-line boundaries.

## 0.2.1 beta / 2026-11-06

- 深睡后按键唤醒时，在已恢复的壁纸中央显示「启动中」。/ Show “Starting…” over the restored wallpaper on a key wake from deep sleep.
- TF 卡在首页首次扫描期间保持就绪时，跳过紧接首帧的重复扫描。/ Skip the second Home scan when the SD card stays ready through the first scan.
- 修复阅读中定期全刷后顶部标题字号变化。/ Preserve reader title sizing after scheduled full refresh.
- 从坚果云同步文档时保留书架封面；新增或更新图书时复用其他未变化的封面。/ Keep shelf covers after document sync and reuse unchanged covers after book imports or replacements.

## 0.2.0 beta r9 / 2026-11-03

- TXT/EPUB索引、元数据与封面统一按媒体会话及文件提交失效，避免同名同大小同修改时间替换后沿用旧内容；冷启动或外部介质交接后首次使用会重建派生缓存。/ Retire TXT/EPUB indexes, metadata and covers at media-session/file-commit boundaries; first use after a cold start or external handoff rebuilds derived caches.
- 拼豆草稿记录最后成功导出的基线；恢复未导出的草稿仍可保存，已导出且未修改的画布不会重复导出，兼容旧草稿。/ Persist the last exported bead baseline, retaining draft exportability and unchanged-export protection with legacy draft support.
- 网页与设备文件操作统一更新所有匹配的字体/壁纸引用；失败明确提示并保留重试意图，不再只更新首个引用或吞掉设置写入错误。/ Repair every matching font/wallpaper reference for browser and device file edits; report failures and retain retry intentions.

- 修复十分钟转深睡时的确定性空指针崩溃：TF电源屏障移除当前Picolibc不支持的全局 `fflush(NULL)`，保留各写入方独立同步和卡状态校验；自动转深睡策略不变。/ Remove the unsupported global `fflush(NULL)` from the SD power barrier to fix its deterministic null dereference during timed deep handoff; retain per-writer syncing, card status checks and the automatic sleep policy.

- 修复真机壁纸预览的左侧缺失、竖条纹及底部按钮区域污染：图片缓存改用旋转感知的逻辑像素接口，补充四种屏幕旋转布局的实际选择器回归。/ Fix wallpaper-preview clipping/vertical stripes and button-region corruption by using rotation-aware bitmap capture/draw, covered by actual picker tests in all four framebuffer orientations.

- WiFi网页文件管理隐藏点号开头的系统目录/文件，并统一拦截直接路径访问和编辑；保留普通目录、固定功能目录内文件与诊断日志的访问。/ Hide dot-prefixed folders/files in browser management and reject direct-path access or editing, while retaining normal files and diagnostics access.

- 修复锁屏等待中的异常被误当成按键唤醒：中断卡低、定时器/浅睡失败和十分钟后电源交接失败均保持锁屏，使用受限轮询保留真实按键出口；失败交接清除旧恢复标记并记录诊断。/ Keep the lock on IRQ/timer/light-sleep and ten-minute power-handoff failures; poll for real wake input and clear stale resume tokens after a failed handoff.

- 设置各子页统一使用无圈×退出按钮，限定按下与抬起均在按钮内，标题及空白不再触发退出；壁纸选择的退出/上级按钮靠近并统一3px圆头线条。/ Use borderless close controls across Settings with bounded press/release targets and inert header space; align wallpaper close/parent controls with matching 3px round strokes.

- 固定壁纸与轮播复用图片浏览器，支持独立退出/上级触区、列表/缩略图与当前选择标识；选择器标题绝对居中、退出×不带圆圈，缩略图按实际可用图片区分文件夹图标；轮播含子目录、禁止根目录，统一验证比例和解码，失败保留配置。/ Share image browsing across fixed/rotating wallpaper with independent exit/up controls, list/thumbnails and selection markers; include subfolders, reject root selection and validate aspect/decoding without replacing settings on failure.

## 0.2.0 beta r7 / 2026-11-03

- 修复部分设备内部设置区无可写空间时，系统/阅读字体、字号、页边距、关机策略等设置无法保存的问题：增长型内容记录改存TF，旧内容先留校验恢复副本、核实TF目标后逐键清退；账号凭据和未知记录保留。/ Recover setting capacity on affected devices by moving growing content records to SD, archiving and verifying recognized legacy records before exact-key retirement while preserving credentials and unknown data.
- 书签、书名、置顶、移出书架、首次入库、逐书操作提示与阅读统计使用一致的存储/备份视图，保留原TF进度格式和新记录优先顺序。无卡内容保存明确失败，不再回填内部设置区。/ Unify content metadata and backup views while retaining the SD progress format and newer-record priority; content saves require SD instead of refilling internal settings storage.
- 增加只读占用与迁移结果诊断；关机策略、自动休眠保存失败就地提示。测试版仍需真机断电和空间回收验证，普通阅读触控与刷新策略不变。/ Add value-free occupancy/migration diagnostics and immediate power/idle preference feedback; physical power-cycle/capacity verification remains pending, with reader input and refresh unchanged.

## 0.2.0 beta r6 / 2026-11-02

- 文件浏览标题栏仅左上角返回按钮退目录，标题/空白不再触发返回；图片视图切换与返回触区分离。/ Restrict file-browser Back to its upper-left button; titles/whitespace no longer navigate and image-view toggles remain separate.
- 持续保存失败仍可锁屏浅睡；主动关机/重启提供重试、确认继续与取消。补充启动设置读取提示、电源错误阶段/错误码和受检轮播游标保存，失败提示不再猜测存储介质。/ Retain RAM in light sleep after save failures; offer retry/proceed/cancel for power actions, surface startup read errors, trace power error codes/phases and verify rotation cursor writes without guessing failed media.

## 0.2.0 beta r5（本地测试） / 2026-11-02

- 系统文字、休眠策略等偏好在写入、提交及独立读回确认后才应用；Banner、阅读偏好与连接配置读取失败时停止覆盖和不完整备份，保存结果未确认可重试。/ Apply preferences only after write, commit and independent readback; reject writes based on failed configuration reads and incomplete backups, allowing retries after unconfirmed saves.
- 锁屏/关机前检查页面保存结果；PMU关机或重启交接失败会恢复可操作原页，保留TF挂载与阅读资源。一次性深睡恢复标记增加保存与消费确认。/ Check pre-lock saves; failed PMU power/restart handoffs return to the usable page with SD and reading resources intact. Confirm one-shot sleep token writes and consumption.

- 增加系统文字的即时NVS回读与电源/启动诊断，记录原始错误码、RAM/持久字号、字体路径摘要及NVS条目统计，不改变字体存储策略。/ Trace typography NVS writes/readbacks and power/boot boundaries with numeric errors, RAM/durable sizes, path hashes and NVS statistics, without changing font persistence policy.

- 修复存储卡管理查看图片后的返回：单击图片任意位置返回原目录，保留分页及列表/缩略图模式；不再进入旧相册或误选设置导航。/ Return image taps to their originating file directory, page and view mode instead of the legacy gallery or Settings tab.
- TF可用时，壁纸选择及轮播记录保存在 `.readpico/settings` 的CRC双副本中，同步并读回后才确认保存；兼容旧NVS选择与配置备份。设置页使用可确认的保存接口，显示失败原因，并对齐壁纸确认按钮的显示和触区。/ Store wallpaper choices and rotation state in synchronized, read-back-verified SD CRC dual slots, retaining legacy NVS reads and backup compatibility; check Settings saves, show failures and align confirmation hit bounds.

## 0.2.0 beta r4 / 2026-11-01

- 文件操作卡片改为贴合底部导航栏的无外框面板，保留向上阴影与背景淡显，重命名/复制/移动/删除横排，四等分与底部导航的中心和分界线对齐。接近屏幕比例的图片提供“设为息屏壁纸”，操作结果以系统标题字号在额头中央短暂显示，约4秒后局部刷新恢复状态栏。/ Anchor a borderless file-action card above navigation with an upward shadow, faded backdrop and one-row actions. Screen-shaped images offer Set as sleep wallpaper; title-sized status notices clear after about four seconds using only a status-strip update.

- 存储卡管理中，pictures与banner pic及其子目录支持列表/缩略图切换，图片文件夹使用组合标识；补齐五个固定目录用途并统一设备/网页的根目录保护。/ Add inherited list/thumbnail modes for pictures and banner pic, image-folder symbols and consistent labels/protection for the five fixed roots.

- 应用页USB连接、状态栏签名和系统语言统一采用Lucide的cable、signature、languages图标。/ Use Lucide cable, signature and languages icons for Apps USB, status signature and system language.

- 修复通知区域被唤醒全刷接管后的过期状态；阅读进度、统计、触控与阅读刷新保持r3行为。/ Consume expired notice state after a wake full-refresh promotion; retain r3 reading progress, statistics, input and reader refresh behavior.

## 0.2.0 beta r3 / 2026-11-01

- 阅读进度在TF可用时保存到 `.readpico/progress`，不再依赖内部NVS可写空间。使用CRC双槽、同步与读回校验，保存失败保留待写状态；兼容读取旧NVS进度，无TF时保留原NVS路径。
- 续读位置、书架/文档列表百分比、首页最近阅读排序统一从持久进度库读取；保存与恢复包含新存储记录，并兼容旧备份。文件修订、清进度与删除仍使旧锚点失效。
- 触控采样、手势、阅读排版及刷新策略保持beta r2行为，本版仅修复进度持久化与相关备份兼容。

Persist progress in CRC-checked SD dual slots with sync/readback verification while retaining legacy NVS reads and no-card fallback. Resume, library percentages and Home recency share that durable store; include it in backups and accept older backups. Preserve revision/deletion invalidation and beta r2 input, layout and refresh behavior.

## 0.2.0 beta r2 / 2026-10-31

- 设置 → 系统与设备新增「记录日志」：两分钟内存采集，结束后保存为 `diagnostics/operation-NNNN.csv`，用于诊断阅读触控；休眠/USB提前结束，不采集正文、文件名、账号、密码，非阅读区隐藏触控坐标。记录容量有界，文件头列出被覆盖条数；失败保留内存，可回设置页重试。尚未改变阅读触控或水波纹行为。
- 已有WiFi连接下自动校时，持久保存上次网络校准时间，PMU时钟同步失败会重试；没有离线主动联网。
- 修复长休眠后首屏计时不恢复、文档内容更新后保存对象失效；退出阅读补计时，内部统计存储失败时可回退TF日记录。保存中的历史故障仍需本Beta真机复测。
- 拼豆5像素定位点、面板安全边距和较深导出水印纳入本次测试版。

Add a bounded two-minute diagnostic capture under Settings → System & device; export to diagnostics after capture, with private text/paths/credentials excluded and non-reader coordinates redacted. Sleep/USB ends capture early, failed export can retry. Reader input/refresh behavior is unchanged. Persist successful online clock calibration and retry PMU writes without starting offline WiFi. Include reading-statistics/progress fixes and bead visual refinements for hardware testing.

## 0.2.0 beta · 2026-10-30

- “应用”页统一传输、存储卡、坚果云和数字拼豆入口；增加六阶拼豆、32步撤回、PNG保存和残局恢复。
- 新增默认壁纸，首次卡就绪时释放到pictures，保留用户自选壁纸及已有同名文件。
- 增加稳定/测试在线更新通道，包含触控事件与升级闪烁修复、网页壁纸文件名保留等改进；上述硬件修复仍需Beta实机验证。

- 第三栏改为“应用”，集中WiFi/热点、USB、存储卡管理、坚果云和数字拼豆；存储容量用文字及圆环显示。数字拼豆支持六阶灰度、32步撤回、清空和TF卡PNG导出。 / Replace Files with an Apps hub for WiFi/hotspot, USB, storage, Nutstore and Cyber Beads, with a capacity ring; add six-tone bead drawing, 32-step undo, clearing and SD PNG export.

- 网页锁屏壁纸选择器显式支持JPG等扩展名；裁剪保存保留JPG/JPEG/PNG原文件名及格式，重名追加序号，不覆盖旧图片。 / Explicitly include image extensions in the web wallpaper picker; preserve JPG/JPEG/PNG names and formats after cropping, numbering conflicts without overwriting existing images.

- 在线升级新增稳定版/测试版通道，默认稳定版；两份发布清单独立校验，安装测试版后可明确确认切回较早稳定版。 / Add separate stable/beta update channels, default to stable, validate each feed independently and allow an explicitly confirmed return from beta to an earlier stable release.

- 触控驱动以有效点数约束报点，清除零点报告的残留按下状态；多点抬手后主坐标只选择仍有效的手指，修正后续轻点及底部触控键可能被旧状态阻挡的路径。 / Bound touch reports by their active count, discard stale down slots in zero-contact reports, and choose an active primary finger after multitouch release so stale state cannot block later taps or touch keys.

- 在线升级的Flash擦写与屏幕扫描互斥，降低欠载触发整屏清理的风险；阶段变化仅刷新内容区，保留五秒进度节流。 / Serialize OTA flash mutations with display scans to reduce underrun-triggered full cleanup; bound phase updates and retain five-second progress throttling.

## 2026-10-29 · Codex · if-ink OS v0.1.7

- 首页最近阅读右列移除类别小字，上移并按字体行高自适应显示最多六篇文章；仅保留行间分隔线，空行同样保留。 / Remove the recent-list category caption and use its height for up to six font-adaptive rows.

- Markdown普通插图与前后文字混排，支持同页多图；长图按整页比例显示。取消所有阅读插图的点击放大，图片区域沿用固定阅读操作。 / Flow ordinary Markdown images with text and multiple images per page; retain full-page tall-image previews. Remove image zoom so all image areas follow normal reading interactions.

- 阅读控制面板底部五个英文标签共用最长标签所需的字号，保持大小一致。 / Share one fitting text size across the five English reader footer labels.

- 设备端Banner编辑的日期、文字高度改为标题同行右侧短滑块；英文Cancel和Save胶囊等宽。 / Use short inline date/text height sliders in the device Banner editor and equal-width English Cancel/Save pills.

- 精简英文界面标签：Recent、Wifi、Nutstore、USB；传输入口在大字号下保持英文单行。

## 2026-10-28 · Codex · if-ink OS v0.1.7 beta r2（仅本地测试 / Local only）

- WiFi文件管理中五类固定根目录标注默认用途与“不可更改”，并统一保护目录本身，保留子文件原有操作规则。

- WiFi网页补充背景缩放、日期及文字上下位置说明；未开启项目的详细设置全部收起，松手立即更新真实预览。

- WiFi管理页Banner改为自动真实排版预览，取消手动确认与浏览器替代排版；新增电脑TTF字体暂存、按内容复用及保存前确认同步到fonts。

## 2026-10-28 · Codex · if-ink OS v0.1.7 beta（仅本地测试 / Local only）

- WiFi／热点管理网页改为 if-ink OS 双栏：Banner 与锁屏编辑、拖放裁剪、独立文字和动态日期、设备原生排版确认；新增 TF 文件下载，保留文档事务与目录写保护。个性化保存使用完整快照及版本冲突检查，超时可回读核实，预览不推墨水屏。 / Add a two-column LAN editor with crop/drop, independent Banner text/date, native layout confirmation and file downloads; preserve document transactions/protected paths, snapshot conflict checks and display-free previews.

- 固件信息页的四行正文改为居中对齐。 / Center the four-line firmware information introduction.

- 修复唤醒按键松开事件可能再次触发休眠：开机和唤醒后等待稳定松开，通信或事件确认失败不重复触发电源操作。 / Consume the full wake press/release and require stable release; failed event acknowledgements cannot replay power actions.
- 在线升级改为分段擦除与有界断线恢复，支持续传及备用线路，仍完整校验镜像后才切换启动槽。进度最多每五秒局部刷新条和数字，阶段变化立即显示，减少下载闪动。 / Use incremental erase and bounded reconnection/range fallback with full validation before activation; throttle bar/count updates to five seconds while showing stage changes immediately.

## 2026-10-26 · Codex · if-ink OS v0.1.6

- 新增系统语言：中文与English即时切换并保存，用户书名、正文、格言和签名保留原文。 / Add persistent Chinese/English system language selection while preserving user content.
- 首页新增“阅读打卡”（Record）与“更多”入口，保留区域长按；详情按日列出，目标设定（Target）支持30至180分钟六档、默认90分钟，随配置备份。热力图与横条统一按目标显示，达标格叠加居中圆头灰色对勾，月初“1”置于左上角。 / Add daily Record/More and a backed-up Target(default90,30–180 minutes), shared heatmap/bar thresholds, centered round-cap completion checks and upper-left month-start labels.
- 四个主页面采用普通同步灰阶刷新，文字、封面与底栏同轮输出；底栏保留现有样式，只驱动变化像素并使用同向擦白。保留阅读水波纹、首页强刷与周期清理。 / Use ordinary simultaneous root-page grayscale with held-equal footer pixels and directional whitening, retaining reader ripple and explicit/periodic cleanup.
- 锁屏壁纸使用完整图片刷新；浅睡与深睡恢复后统一清理首个完整页面，避免壁纸参考帧不一致。 / Present wallpaper with full image refresh and clean the first complete wake target from a consistent baseline.
- 固件信息更新为Obsidian、Send to E-ink Reader与坚果云的四行简介，精简来源注明并补齐内建字库。 / Update the firmware information introduction, attribution and built-in glyph coverage.

## 2026-10-23 · Codex · if-ink OS v0.1.5

- 四个主页面统一同轮分区刷新，底部80像素使用原校准灰阶；底栏未变化时保持，不增加串行补刷，现有阅读水波纹与手动/周期清理保留。 / Unify root-page scan phases with calibrated80px navigation; hold unchanged navigation without serial replay and retain reader ripple/full cleanup.

- 统一设置页图标：系统文字使用Aa、签名使用钢笔，区分壁纸与Banner，并为电池和BOOT采用同系列图标。 / Unify Settings icons with Aa, a pen nib, distinct wallpaper/banner symbols, and matching battery/BOOT icons.

- 插件Send to E-ink Reader 0.1.8已发布，图片默认关闭；固件0.1.5提供对应Markdown图文支持。接通插件扁平图文导出：可设置设备分辨率及灰阶（默认684×1216/16），图片采用不可变内容命名，附件核验后发布正文，并支持本地文件夹导出；纯文本路径保留。 / Connect flat image exports with configurable device dimensions/levels, immutable asset names, verified asset-first publication, local export and text-only compatibility.
- Markdown图片缓存按内容及CRC校验复用、损坏重建和有界淘汰；调整长图预览及PSRAM视口，图片进出清理灰阶，保持纯文字水波纹。 / Reuse validated bounded image caches, rebuild corruption, improve tall-image previews and PSRAM viewports, and clean image transitions while preserving text-only ripple turns.

## 2026-10-21 · Codex · if-ink OS v0.1.4

- 内置思考大猩猩PNG，卡就绪时校验解压至banner pic/思考大猩猩.png，仅作为可选素材，不改当前Banner设置或覆盖同名文件。 / Bundle optional ape artwork, install a checked PNG when TF is ready, and preserve preferences and existing files.

- 坚果云新增PNG/JPG/JPEG图片与TTF字体下载，自动存入pictures/fonts，保留原有书籍/文档分类、校验及失败回滚；正在使用的字体需先切换后才能覆盖更新。 / Add cloud PNG/JPEG and TTF downloads into pictures/fonts, retaining reading-file routing, verification and rollback; switch away from an active font before replacing it.

- 移除首页长按Home打开旧“功能”菜单的入口，阅读中的长按返回首页保持不变。 / Remove the legacy function-menu shortcut from Home; retain long-press return to Home while reading.

- 文档库为空时，首页右侧最近阅读列表自动显示第二本起的最近图书，保留标题、进度条和分割线；添加Markdown后恢复文档列表。 / When the document library is empty, Home lists recent books after the featured one, retaining titles/progress/dividers; adding Markdown restores the document list.

- 网页刷机先校验全部镜像的实际长度、摘要与应用身份，固定同批快照后才打开串口。 / Verify all image bytes, hashes and app identity before opening the selected serial port.
- 目录标题保持整行字体来源，选中灰底正确融合字形边缘；首行缩进以真实汉字宽度计算。 / Keep title-face selection stable through truncation, blend glyph edges into selected rows, and measure indentation with a real CJK glyph.
- 书架与设置采用同步柔和分区刷新，保留导航栏和周期清理；纯文字水波纹减轻短暂加深。 / Use simultaneous soft/calibrated regions on shelves and settings, retain navigation/cleanup, and soften text-only ripple transients.
- 深睡唤醒可复用校验后的锁屏参考并续读TXT、EPUB或Markdown；异常复位、缺卡、缓存损坏、文件或固件变化回退普通启动。 / Resume TXT/EPUB/Markdown from a validated retained-panel reference; faults, missing media and changed builds/files use normal boot.

## 2026-10-19 · Codex · if-ink OS v0.1.3

- 修正书架翻页的局部刷新范围，覆盖上移后的封面顶部。 / Include the raised cover grid in shelf page refreshes.

- Banner文字放宽至四行，编辑键盘新增“换行”并支持四行光标编辑与保存校验；启用背景图时，与下方阅读记录的分割线贯通两侧。 / Support four-line Banner text with explicit newlines and multiline editing, validate layout on Save, and span the divider edge to edge when artwork is enabled.

- Banner改为背景、日期、文字独立叠加；背景可选无图或TF图片，日期用上下箭头调位，文字关闭后隐藏详细控件，字号收进字体页；对齐图标同行，文字高度可跨整个Banner调节，选图合并一页，开关和箭头精简，移除英文品牌行，保存/取消采用白底黑框胶囊；文字设置等高分行、内容摘要及圆形圆头箭头统一。日期与文字默认白描边，示例采用白底思考猩猩PNG，保留原位预览、取消/保存及旧配置迁移，见[Banner设置](BANNER.md)。 / Compose independent background, date and text layers with outlined overlays, arrow-positioned dates, conditional text controls, a font-page size slider and a white-background thoughtful-ape sample; retain in-place drafts and migrate legacy settings.

- 首页长按Banner后原位预览，下面的阅读记录/最近阅读区域改为文字、字体、字号和排版控件；新增格言上/中/下三种垂直对齐，日期与英文行固定，偏好随配置备份恢复。 / Keep the Home banner preview in place and replace the lower sections with editing controls. Add top/center/bottom quote alignment while keeping date and brand fixed, with backed-up preferences.

- 首页长按阅读记录进入独立日/周记录页，日期由近到远、圆角横向时长条（日用分钟、周用小时/分钟）、左右翻页并适配系统字号；TF按年归档，不设固定天数淘汰，迁移既有30天记录。双副本校验、缺卡补存及首页归档读取保持统计连续，见[阅读记录](READING_HISTORY.md)。 / Add long-press daily/weekly reading history with duration bars and type-aware pagination. Archive yearly on TF without age-based eviction, migrate recent totals, retain checked copies and recover pending records; share archived data with Home.

- 首页最近阅读封面区域左右各扩8px、向上增加12px，保持原比例与7px圆角，书名和进度位置不变；触区和局部刷新覆盖扩大的区域。 / Enlarge the Home cover slot 8px on each side and 12px upward, preserving proportions, corners and caption anchors; expand hit and redraw bounds accordingly.

- 首页最近阅读改用书架的完整比例封面缓存，在既有区域内完整缩放居中，按最终尺寸统一7px圆角；保留标题、进度条及区域高度。 / Share the shelf’s aspect-preserving cover cache on Home, contain and center artwork, and apply final-size 7px corners without moving captions or progress.

- 书架进度条收窄至统一标准封面比例宽度；书名保持独立栏宽。无封面书籍统一深灰底、上部居中白色书名和下部白色作者，无装饰并自动重建旧缓存；2×2模式的封面与说明整体下移、均衡行内留白，继续共用原比例和7px圆角规则。 / Narrow shelf progress bars to the standard cover aspect width independently of captions. Use one undecorated dark-gray automatic cover with white title and author, invalidate old caches, and center large-cover blocks vertically while retaining aspect ratios and 7px corners.

- 内容页顶部胶囊压缩至64px，展示区起点提前52px；三列外侧单元格靠近屏幕边缘。书架封面保留原始比例、完整缩放并使用7px圆角，宽图在统一高度区域上下居中，书名与进度条使用独立统一栏宽，独立版本缓存自动绕开旧裁切图，保留逐张空闲解码。 / Compact the content header, widen the three-column shelf and raise its grid 52px; contain full cover aspect ratios with 7px corners, centered width-limited images and uniform caption/progress widths, plus separately versioned caches while retaining one idle decode per tick.

- 全局状态栏高度56px、文字/电量中心上移10px；首页按56/300/340/440/80px分配，其他产品页的上部内容和命中同步上移24px，保留底部导航和键盘定位。 / Share a 56px status band with text and battery raised 10px; use 56/300/340/440/80px Home sections, raise upper page anchors and their hit targets 24px, and retain bottom navigation and keyboard placement.

- 锁屏壁纸可选固定图片或自选TF文件夹轮播；每次休眠随机选本层JPG/JPEG/PNG，多张可用图片时连续不重复，并跨重启记住上次选择。空目录/坏图不能启用；目录失效时回退默认壁纸，配置备份保留轮播目录。 / Choose a fixed image or a TF folder; randomize direct JPG/JPEG/PNG images per sleep without consecutive repeats when alternatives exist, retain the last choice across reboots, reject unusable folders, fall back safely and preserve the folder in backups.

## 2026-10-18 · Codex · if-ink OS v0.1.2

- 修复独立Markdown字体未纳入配置备份校验而导致备份失败的问题；恢复后保留文档字体和基础操作分区。 / Include the independent Markdown font in validated backups and retain document fonts and tap layouts after restore.
- 启动联网功能时扫描附近已保存WiFi，优先较强信号，失败时轮换候选，保留手动选网；修复失败后重新进入功能页不能重连的问题。 / Scan for nearby saved WiFi at network startup, prefer stronger signals and rotate failed candidates while honoring explicit choices; recover failed sessions on reentry.
- 阅读面板第三个快捷按钮切换当前页“添加书签／取消书签”，底部“书签”改为打开书签列表。 / Toggle the current bookmark with the third quick action; open the bookmark list from the footer.
- 移除阅读面板四个快捷按钮上方的横向分割线。 / Remove the horizontal rule above the reader panel's four quick actions.
- 基础操作缩略图移除底纹、选择文字及比例说明，以留白间隔的深色外框指示选中布局。 / Simplify tap-layout diagrams with a separated dark selection frame and no texture or selection/ratio captions.
- 扩大列表翻页触区，修复书架箭头刷新不完整，左右实体键可在多页列表中翻页。 / Enlarge pagination targets, cover complete shelf arrows during refresh, and paginate multi-page lists with side keys.
- 阅读面板循环切换常规、普通全屏、沉浸全屏且保持展开；新增共享的横向或纵向点击分区和同步操作示例。面板背景淡化并加细渐变阴影。 / Cycle three persistent layouts without dismissing controls; share column/row tap regions with guidance, fade the backdrop and add a narrow shadow.
- 文档文字设置合为一页，三级标题实时预览、正文示例及独立字体保存。 / Consolidate Markdown typography into one page with live heading labels, a body sample and independent font persistence.
- 首页强刷改为单轮完整灰阶目标输出；采用较稳定的RTC分频源及仅利用已连接WiFi的空闲后台校时。WiFi/热点选择页精简文案并统一图标。实际残影和走时效果待真机验证。 / Use one full-grayscale target scan for Home; adopt the divided RTC source and idle time calibration over existing WiFi. Simplify transfer choices and align icons. Optical results and clock drift still require hardware validation.

## 2026-10-16 · Codex · if-ink OS v0.1.1

- 首页最近阅读标题行右侧增加注释字号的“markdown文档”，右对齐。 / Add a right-aligned caption label for recent Markdown documents.

- 首页最近阅读的图书/文档竖分隔线与板块横分隔线统一灰度和2px粗细，上端对齐标题文字顶部。 / Match the recent-reading column divider to the section rules in gray and 2 px thickness, starting at the title's ink top.

- 内容与文件页底部分页箭头、统计文字及触区上移24px，与导航栏留出间隔；列表和书架预留相应空间。 / Raise shared pagination and hit targets by 24 px, reserving space above navigation.

- 清理正式界面剩余圆角分区：传书/USB信息区、字体/壁纸/图片列表、图书与文档管理及排序页统一白底深浅分割线；保留操作控件与详情/确认浮层。 / Flatten remaining production sections and lists with shared dividers, retaining functional controls and detail/confirmation overlays.

- 设置页顶部口号改为半灰色，Pico首字母大写。 / Render the settings slogan in mid-gray and capitalize Pico.

- 无线网络页去除区块及连接/扫描操作的圆角边框，统一深色分区线和浅色列表线；设置进入的配网页返回设置，模拟器保留独立来源。 / Flatten WiFi sections/actions with shared dividers and return Settings provisioning to Settings, retaining its origin in the simulator.

- 移除系统对比度入口与调节，旧配置不再生效且保持备份兼容；压缩设置顶部名称区，同行右端显示“支持md文档的pico固件”。 / Retire contrast control while retaining backup compatibility, compact the settings identity area and place its slogan at the right.

- 新增独立GitHub稳定源在线升级：检查后确认，后台流式写空闲槽，校验S3/项目/版本/分区/大小/SHA256与镜像；进度每秒灰阶差分，取消/失败保留当前系统并回收临时WiFi。稳定通道等待正式版发布再开放。 / Add a GitHub stable updater with confirmation, validated inactive-slot streaming, throttled gray progress and cleanup; leave availability disabled until a tested stable release.
- 项目仓库迁移为if-ink-OS，站点链接同步；更新协议使用固定仓库/资产编号，固件内部Read_Pico_IF身份及已发布版本不改。 / Rename the repository and migrate site links, addressing updates by stable IDs while retaining image identity and released versions.

- 坚果云图标按官方参考重新描绘左下饱满果身、右上果帽、弧形分界及弯柄，沿用单色描边。 / Redraw the Nutstore icon from the official reference with a full lower-left body, upper-right cap, curved seam and stem in monochrome strokes.

- 设置收敛为账号与链接、显示与个性化、系统与设备三分区；固件信息一屏展示功能与kiikoread来源，本地升级统一从页底进入，在线升级暂未开放并明确提示。 / Regroup settings into three sections and add a single-screen firmware overview, attribution and update entries; local update remains available and online update is explicitly unavailable.

- 定向采纳rc95驱动释放和失败重试；保留IF首页清白、完整灰阶及现有双道水波纹，睡眠前同步收尾。 / Adopt rc95 drive release/retry without changing IF optical policies; finish cleanup before sleep.
- 连续阅读改为按行/表格块可停止、续画的下一页预绘；长章节缓冲按需增长，EPUB标题/锚点池化并重建独立版本索引，插图优先回收可重建字形/预绘。 / Add resumable prefetch, grow line scratch on demand, pool EPUB titles/anchors with versioned caches and prioritize images over rebuildable caches.
- 改善TF检测未知状态、挂载降速重试与USB失败收尾，保留真实拔卡失效锁存及存储独占。 / Harden unknown SD detection, bounded mount retries and USB teardown while preserving removal latches and exclusive access.
- 撤下微读传书及其构建依赖，文件页保留WiFi/热点、坚果云同步、USB连接三入口；坚果图标沿用斜放果实、果帽与短柄。固定books/fonts/markdown，取消自定义根目录并保护标准根目录，旧文件原位保留。 / Retire WeRead and its build dependency, retain three transfer routes and redraw the tilted Nutstore nut. Fix media roots and protect them without moving legacy files.

- 修复目录百分比拖动被主循环取消；阅读滑块仅更新动态控件，复用正文及有界的系统／阅读字体缓存，减少拖动中的整页绘制和读卡。 / Fix TOC drag cancellation and repaint only dynamic reader controls, reusing prose and bounded UI/reading font contexts.

- 按真机反馈精简阅读操作示例并为装配遮挡预留底部安全区；全屏阅读跨内容／重启记忆，控制面板按钮压紧行距，底部选中改短粗线。 / Refine guidance with a bezel inset, persist full screen, tighten panel text and mark reader tabs with a short line.
- 页边距改独立逐像素调整，段距细化至1%；统一滑块松手提交并修正端点跳档，阅读线位置按钮分开。重排后更新插图缓存。 / Decouple pixel margins, refine paragraph steps and slider release handling, separate rule controls and refresh reflow images.
- 取消四种双指方向滑动，手势与候选操作分别集中一页，行内显示绑定；旧12槽配置仍兼容并清除停用绑定。 / Retire two-finger directional swipes and show eight gestures and action choices on single pages with legacy-format compatibility.
- 主导航渐变阴影9px缩至7px；首页主动强刷使用白底清屏及完整48相灰阶波形，普通导航保持原刷新策略。 / Narrow navigation shadows and use white-baseline full grayscale cleanup for explicit Home refreshes.

## 2026-10-15 · Codex · if-ink OS v0.1.0 开发版

- 操作示例原文及竖向分区线延伸至底部，浮层说明统一白描边，实体按键提示字号与中部一致；调整顶部文案及居中标题。 / Extend guide prose and dividers to the bottom; unify outlined instructions and center the header.

- 阅读面板章节信息左对齐，“返回跳转前”收至同一行右侧小字，取消独立返回行。 / Left-align chapter details and place the compact return action at the right of the same row.

- 修正阅读操作示例顶部/底部误显示黑底的问题；示例正文按实际字宽自动换行铺满阅读区域。 / Fix black guide bands and wrap sample prose to the reading width using actual font metrics.

- 阅读控制进一步统一：真实阅读底图的点击分区示例、可拖动跳转滑块、四个主面板快捷按钮、书签一键切换、一对一快捷手势及阅读线样式预览。 / Refine reader guidance, release-to-seek progress, four panel actions, bookmark toggle, unique gesture bindings and selectable rule previews.

- 重整阅读控制：统计常驻主面板，统一目录/书签/文字/版式/更多入口及系统文字白底列表；固定单击分区，手势快捷默认留空，支持可选双指操作与首次阅读引导。最小边距8px，移除晃动检测；快捷偏好加入兼容旧版本的配置备份。 / Rework reader controls with inline statistics, shared destinations and system-type white lists; fix tap zones, default shortcuts to unbound and add optional multitouch/help. Reduce the minimum margin to 8 px, remove shake detection and back up shortcut preferences with legacy compatibility.

- 底栏未选中背景略加深，白色主体及选中按钮向灰色区域投下浅阴影，保持白区连续及图标原配色。 / Slightly darken inactive navigation and cast shallow shadows from the continuous white body and selected tab onto gray regions, retaining icon colors.

- 文件页四个传输入口使用正文字号，较大字号下按语义分行。 / Use body type for transfer labels, wrapping semantically at larger sizes.
- 记住最近8个WiFi名称和密码；点选已保存网络直接连接，遗忘只清除当前网络，旧单网络配置自动兼容。 / Remember eight WiFi profiles; selecting a saved SSID skips password entry. Forget only the selected profile and accept legacy single-network settings.
- 坚果云同步进度最多每秒更新，使用灰阶差分且不累积整页清屏计数；保留手动强刷和必要的清残影刷新。 / Throttle cloud progress to once per second and use gray differences without advancing page-cleanup counters; retain explicit and necessary full refreshes.

## 2026-10-11 · Codex · if-ink OS v0.1.0 开发版

- 关机睡眠加入无操作自动休眠：关闭/1/3/5/10/30分钟，默认5分钟；真实输入重置、后台刷新不重置，传输及USB占用期间暂停，完成后重新计时。休眠前保存阅读，唤醒回原页，偏好纳入配置备份。 / Add idle sleep at off/1/3/5/10/30 minutes, default 5; input resets it while redraws do not. Suspend during transfers/USB and restart afterward; save reading before sleep, resume the page and back up preferences.

- 日期与时间页新增状态栏日期开关和五种数字格式，选择后立即应用；时间始终显示，偏好随配置备份且兼容旧备份。 / Add a status-date toggle and five numeric date formats applied immediately; retain time and include preferences in configuration backups with legacy compatibility.

- 加深分区线、淡化并延长图标列表条目线；文件页传输入口置于存储信息上方，移除根目录计数标题。底栏选中白底融入正文，未选中中灰底并加边界。 / Darken section lines and extend pale item separators; place file transfer above storage without a root-count heading. Active white navigation joins the body; inactive gray quarters carry boundaries.

- 首页日历居中并固定位置/标准英文，最近阅读标题单行截断；图书页按字号切换3×3/2×2，首行书名位置固定。统一白底及状态栏字号，文件/设置移除模块框，内容/文件共用靠底部分页。 / Center and fix the home calendar with standard English labels; use single-line recent titles and size-dependent 3×3/2×2 shelves with fixed title anchors. Unify white surfaces and status type, remove file/settings module frames and share bottom pagination.

- 系统文字改用居中模块标题及 S/M/L/XL 正圆按钮；统一标题/正文/注释三档，列表行高、分页与点击随字体度量适配，首页 XL 显示三条最近文档。状态栏、Banner及内容胶囊保留独立尺寸。 / Use centered module headings and circular S/M/L/XL controls; unify title/body/caption roles and measured list heights, paging and hits. XL shows three recent documents; keep status, banner and capsule independent.

- 合并系统字体/字号为“系统文字”，提供小、标准、大、特大及TF字体选择；统一系统文字层级，放大文档标题，固定控件按空间收敛。旧字号/备份兼容，阅读字体与格言保持独立。 / Combine UI face and size into System text with four presets and TF fonts; normalize type roles and enlarge document titles with bounded controls. Preserve legacy settings/backups and independent reading/quote typography.
- 新增电池管理，显示电量、电压、充电状态及24小时/七天实际电量记录；运行时十五分钟采样，TF双槽持久化，休眠空档留白，不提供分项耗电排名。 / Add battery management with charge, voltage, charging status and measured 24-hour/seven-day history; sample while awake every fifteen minutes, persist dual TF slots and leave sleep gaps blank without feature energy rankings.
- 移除阅读票根锁屏入口与绘制，仅保留壁纸及内建默认画面回退。此轮为本地开发预览，不制作或发布刷机包。 / Remove ticket lock entry/rendering, retaining wallpaper with bundled-image fallback. This round remains a local development preview without installation packages or publication.

## 2026-10-10 · Codex · 插件独立发布

- Ob插件0.1.5命名为Sent to E-ink Reader，作者ifRecyclable，独立源码与安装包发布到GitHub Sent-to-E-ink-Reader。保留内部插件/命令/密码存储标识和现有配置；继续手动发送原名Markdown纯文本。 / Plugin 0.1.5 is branded Sent to E-ink Reader by ifRecyclable and independently published on GitHub. Preserve plugin/command/secret identities and settings, retaining manual flat-filename Markdown text delivery.

## 2026-10-10 · Codex · Markdown 表格阅读

- IF版本if.8新增原生Markdown表格：细线网格、浅灰粗体表头、列对齐、单元格换行、长表续页重复表头，过宽表格按列名与内容纵向展开。沿用文档字体/字号及粗体、斜体、高亮；保留既有正文偏移以恢复进度与书签。表内图片显示描述文字，表外图片沿用原有阅读方式。 / IF if.8 adds native Markdown grids, gray bold headers, column alignment, wrapping, repeated continuation headers and stacked wide tables. Keep document typography, emphasis, highlights and text offsets for progress/bookmarks; table images show their descriptions while ordinary images retain their existing behavior.

## 2026-10-10 · Codex · 同步说明与传输入口文案

- IF开发版if.7按用户文案更新坚果云设置的七条使用说明，标题与账号字段同字号，长句自动折行；文件页改为“微读传书”“USB连接”，USB图标改为插头轮廓。 / Development if.7 updates seven Nutstore instructions with a matching heading size and wrapped bullets, renames transfer entries and replaces the USB symbol with a plug outline.

## 2026-10-09 · Codex · 插件发送窗口简化

- Ob插件0.1.4仅显示“正在发送”和成功/失败结果，完成后保留一个“完成”按钮；去掉取消后续发送、技术回执与重复通知，失败保留简短原因。关闭窗口发送继续，完成后通知；云端内容校验与现有配置保留。 / Plugin 0.1.4 shows simple sending/success/failure states and one Done button, removes cancellation/technical receipts and duplicate notices, and retains concise failure reasons. Closing the window continues sending and reports the outcome once; cloud verification and settings remain intact.

## 2026-10-09 · Codex · TF同步假成功修复

- IF开发版if.6修复FatFs不允许重命名覆盖导致日志更新失败、回滚删除新文件却报成功；日志和日期/置顶/同步索引采用TF兼容替换，完整候选先提升再恢复，phase3只验证。恢复后目标/附件长度和SHA256符合才成功，首次/更新/失败/候选恢复回归使用TF同样规则。 / Development if.6 fixes false sync success when FatFs rejects checkpoint replacement and recovery rolls back the body. FAT-compatible journal/index replacement, candidate promotion and phase-3 verification require installed size/hash matches before success.

## 2026-10-09 · Codex · 扁平纯文本同步

- IF开发版if.5只列云目录直属MD/EPUB/TXT，忽略旧清单/版本目录但不删除；无强版本标记二次读取核对SHA256，GET省略ETag不再单独阻止普通文件。 / Development if.5 lists direct MD/EPUB/TXT, leaves legacy manifests/version folders untouched, and double-hash verifies bodies without strong validators.
- Ob插件0.1.3直接写原名MD，同名最后实际写入覆盖，PUT后准确字节/hash回读。第一阶段图片转文字说明，不读附件、不建目录/清单；本地MD图片阅读保留。 / Plugin 0.1.3 sends text-only original MD names with last-write replacement and exact readback; image placeholders avoid attachments/manifests while local image reading remains available.

## 2026-10-09 · Codex · EPUB栈优化与WiFi文档上传

- IF开发版if.4采纳上游rc88提交`c99400aa`的EPUB元数据/封面临时状态转PSRAM及12 KiB主任务栈，章节HTML样式状态也移出栈；保留rc83 IF功能，真机EPUB重启仍待复测。 / Development if.4 adopts rc88 commit `c99400aa`'s PSRAM-backed EPUB metadata/cover scratch and 12 KiB main stack, and moves chapter HTML style state off-stack. IF remains based on rc83; reported device reboots await verification.
- EPUB接入上游图文流排，小注图与前后正文同页，多图接排；未知尺寸及MD长图保留整页回退。取消书架封面提起，修复切书后预渲染失效，纯文字页不取消已有预渲染。 / Adopt upstream EPUB image/text flow with small note icons and multiple images on text pages; retain unknown-size/Markdown whole-page fallback. Remove cover lift and repair prefetch after switching and on text turns.
- WiFi/热点网页新增上传文档，非空MD最多256 KiB固定进入markdown，经文档事务验证与替换；浏览目录上传MD同样接入，失败保留旧正文，同名需确认。 / Add a dedicated WiFi/hotspot uploader for nonempty MD up to 256 KiB into markdown through document validation/replacement transactions; browser uploads use it too, failures preserve old bodies and replacement requires confirmation.

## 2026-10-09 · Codex · TF卡重新插入恢复

- IF开发版if.3在拔卡后先释放页面句柄和卡上字体，重新插卡时自动触发一次显式重新挂载，并通知当前页面重扫；失败不反复重挂，USB存储期间不抢占卡。包含if.2的界面和云端诊断修复，热拔插仍待真机复测。 / Development if.3 closes page handles/card fonts on removal, remounts once on reinsertion and notifies the active page; do not repeatedly retry failures or take media from USB storage. Includes if.2 fixes; hardware hotplug verification remains pending.

## 2026-10-09 · Codex · 首次真机反馈修复

- IF开发版if.2修复Banner缓存的逻辑/物理旋转坐标转换，避免内容缺失和覆盖状态栏；输入框整行共用基线。 / Development if.2 converts cached banner pixels between logical and physical rotations and uses one input-field baseline.
- 坚果云HTTPS连接等待增至15秒、接收5秒，短暂连接/传输中断最多两次重试；版本与内容校验保留，失败详情留在页面并生成不含私人内容的网络诊断文件。 / Allow 15 seconds to connect and 5 seconds per read, retry transient transport failures at most twice, retain integrity checks and display persistent errors with code-only diagnostics.
- Ob插件0.1.2上传正文后回读原始字节及SHA256，成功窗口显示收件文件夹与清单/正文路径；真实账户与设备链路仍需继续验收。 / Plugin 0.1.2 verifies uploaded body bytes/hash and shows actual inbox/manifest/body paths; real account/device validation continues.

## 2026-10-09 · Codex · 插件收件设置简化

- Ob插件0.1.1直接填写收件文件夹（默认PicoBox），自动生成URL；第一版统一按文件名覆盖，取消namespace设置，多Vault分组留待后续。旧URL/账号/密码存储标识保留，修改笔记仍需手动发送。 / Plugin 0.1.1 accepts an inbox folder (default PicoBox), derives its URL and uses filename-only updates without a namespace setting; preserve existing URL/account/secret references and keep sending manual.

## 2026-10-09 · Codex · 审阅问题修复

- 设置文字锁屏后保留普通草稿和候选；密码清空时同步重置光标与显示状态，唤醒后可继续输入。 / Preserve ordinary drafts/composition on lock and reset cursor/reveal state when clearing passwords.
- 恢复配置前保存整组旧状态，普通写入失败回退，回退失败保留TF材料并阻止覆盖备份；旧存储回放测试停用，维护示例统一使用隔离测试。 / Snapshot previous settings/history/network/cloud state before restore, roll back ordinary failures and preserve retry material; retire legacy storage-replay tests in favor of isolated checks.
- 插件兼容安全裸版本串的条件更新，无变化只读确认；不支持的图片警告后转文字占位，避免整篇被拒收，提供本地测试安装指南。 / Support conditional updates using safely quoted bare version tokens, read-only no-op confirmation and escaped placeholders for unsupported images; provide local test installation instructions.

## 2026-10-08 · Codex · 充电图标辨识度

- 充电时固定空心电池加黑色实心闪电，实际电量继续显示在左侧数字；结束充电后恢复按比例填充，重绘先清空电池内部以免残留旧电量块。 / Show an empty battery with a solid black bolt while charging, retain the numeric charge and restore proportional filling afterward; clear the interior before drawing to prevent stale fill.

## 2026-10-08 · Codex · 模拟器首页续读

- 修复首页最近阅读进入文档/图书时默认第0页覆盖已保存位置；跨页面打开按原文字节位置恢复，独立帧进程退出前保存当前进度，内容页与首页重复进入均续读。 / Resume saved text offsets when home opens documents/books instead of forcing page zero; persist current progress between host frame processes so both entry points repeatedly resume correctly.

## 2026-10-08 · Codex · 首页文字设置精简

- 放大效果预览、修改字号、文字排版标题及当前字号；移除滑轨两端数字，四种排版使用原生三线对齐图标，选中灰底白图标。 / Enlarge preview/size/alignment captions and the current size, remove slider endpoint numbers and use native three-stroke alignment symbols with dark-gray selected backgrounds and white icons.

## 2026-10-08 · Codex · 内容页胶囊切换

- 图书/文档切换改为一体式双段胶囊，下方分别标注EPUB/TXT与Markdown，中文31px、英文23px，选中底色与导航栏统一深灰；两段均可整块点击，直接切换而无动画。 / Use one two-segment capsule for books/documents, with 31px Chinese labels, 23px format subtitles, a shared navigation dark-gray selection and full-segment hit targets, switching without animation.

## 2026-10-08 · Codex · Markdown 分层字号与文字样式

- 文档新增正文/H1/H2/H3独立字号及当前字体预览，滑动松手保存、取消恢复；与图书字号独立、纳入阅读配置备份，重排按文字位置续读。四至六级标题采用正文大小加粗。 / Add separate Markdown body/H1/H2/H3 sizes with actual-font previews, release-to-save and cancel behavior, independent book sizes and backup support; preserve text position on reflow and render lower headings bold at body size.
- 保留粗体、斜体及Obsidian的灰底高亮和组合，代码/转义保持原样，合成字形复用已有缓存，不增加字体包或外部依赖。 / Preserve bold, italic and Obsidian highlights/combinations, keeping code and escapes literal and synthesizing styles from the existing glyph cache without extra fonts or dependencies.

## 2026-10-08 · Codex · 移除蓝牙翻页器

- 取消蓝牙翻页器/扫描/按键学习设置、状态栏图标、阅读按键处理、主循环启停轮询及WiFi的蓝牙暂停调用；移除组件/图标/专用测试及编译依赖，默认/CI关闭Bluetooth协议栈。无线连接仅保留WiFi和坚果云，下方分组向上收紧；旧设置备份中的蓝牙位忽略，其他设置仍兼容恢复。 / Remove Bluetooth page-turner UI, status icon, input handling, lifecycle polling, network pause hooks, component/assets/tests and build dependencies; disable the stack in default/CI builds, tighten settings and ignore the retired backup bit.

本地默认配置编译后的应用镜像为3,659,104字节，4MiB程序分区剩余约13%；真机验收待完成。 / The local default app build uses 3,659,104 bytes, leaving about 13% of its 4MiB slot; hardware validation remains pending.

## 2026-10-08 · Codex · 首页文字效果预览与排版

- 阅读热力图中未阅读与未来日期统一极浅灰框白底，保留今天标记及月初数字。 / Give unread and future heatmap dates the same faint white-cell style, retaining today and month-start markers.

- 阅读热力图在月初方块右上角标小数字「1」，浅底黑字、深底白字，包括当前周的未来日期，保留周行月份标记。 / Mark first-of-month heatmap cells with an upper-right “1”, switching black/white against the fill, including upcoming days while keeping row month labels.

- banner英文品牌行两侧增加1px灰色细横线，与文字墨迹中心对齐，整体588px、略短于612px模块分割线，设置预览同步。 / Flank the brand with vertically centered thin gray rules spanning 588px together with the text, slightly inset from 612px module dividers; share them with the settings preview.

- banner三行视觉间距加至14px，前两行固定居中；格言默认居中，设置预览页在字号下增加左对齐、右对齐、居中、两端对齐，选择后更新并保存，排版纳入备份。两端对齐逐行铺满，英文优先扩词距，单字居中。 / Increase banner ink gaps to 14px, center its first two rows and default quote, and add four persistent preview alignment controls below size, including per-row justification with English word-space preference and single-character centering.

- 「首页文字」增加与首页同尺寸、实际字体的banner预览，修改文字/字体后回此页；字体下方增加48–120px字号滑块（默认96px、2px步进）。松手后更新预览并保存有效字号，超过两行时保留原值；字号纳入设置备份。「完成」返回首页。 / Add an actual-size banner preview and a 48–120px size slider; text/font edits return to preview, release saves a fitting size with the two-row limit, backup includes size and Done returns home.

## 2026-10-07 · Codex · Pico Reader IF Edition（0.3.3-rc83-if.1，开发版）

- 设置顶部头像/设备名编辑块改为无框只读系统信息，版本基线说明使用23px小字，原高度保留，下方分组位置不变；移除个人资料/头像选择界面及对应预览，旧字段和备份兼容保留。 / Replace profile editing with borderless system/rc83-base information at the original height, retire avatar/name UI and keep legacy backup compatibility.

- banner日期行自动取最长日期单行能容纳的最大字号；格言真实96px、最多两行，超限拒绝保存/字体变更。三行以相同视觉小间距居中偏上，折行仅向下新增，不移动前三行。内建字体上限与TTF统一120px，维持原缓存预算。 / Fit the largest single-row date, render real 96px quotes with a two-row save limit, keep equal ink gaps and fixed above-center anchors, and align UI/TTF size caps at 120px without increasing the cache budget.

- 首页月份标记与星期字号一致，最近书名/文档名字号提高；banner改为日期（公历/星期/离线农历）、小字品牌、大字自定义文字三行，取消长按提示，第三行支持独立TF字体及备份。修复宿主ImageIO多余翻转导致EPUB封面/内页图片颠倒的问题，真机解码不变。 / Unify calendar label sizes, enlarge recent captions, add the three-line lunar-date/brand/custom-text banner with independent font/backup, and fix extra host image flipping without changing device decoders.

- 首页顶部增加大字日期及可长按编辑的固定格言banner，格言纳入设置备份；阅读记录移至中部、最近阅读贴近底栏。热力图收紧列间距、取消倒角，以短横线标记今天，并在含月初的周行左侧显示英文月份缩写。 / Add a large date/editable fixed-quote banner with backup support; place history above bottom-aligned recent reads, using tighter square heat cells, today underlining and month-start row labels.

- 底部导航选中样式改为占满四分之一屏宽及80px全高的矩形，使用深灰背景和白色图标，取消圆角及内边距。 / Fill each selected navigation quarter with a full-height 80px dark-gray rectangle and white icon, without rounded corners or inset margins.

- 首页文档标题与书名字号统一，标题和新增极简进度条整体在行内垂直居中，空行保留清晰细分割线；书名下新增「阅读进度x%」。 / Match recent book/document caption sizes, center document title/bar groups within ruled rows and show the book reading percentage below its title.

- 首页最近阅读移除「查看详情」；加宽两栏间距并增加细竖线，文档区固定四行，空行保留，上下均有分割线。 / Remove the recent-read header action, widen/divide the columns and reserve four ruled document rows, including blanks.

- 首页取消最近同步文稿板块，「继续阅读」改为「最近阅读」；左窄列显示最近图书封面、无数字进度条及书名，右宽列列出最近读过的三篇文档，分别点击续读。 / Replace home resume/sync sections with recent reads: a narrow book-cover/progress/title column and a wider three-document reading-history list, each tappable to resume.

- 取消图书收藏入口、封面标记及收藏优先/筛选；图书与文档共用一致的排序弹窗，四种模式和方向分别记忆，置顶始终优先。旧收藏及筛选位仅兼容保留，不隐藏内容。 / Retire book favorite UI/badges/filters and unify book/document sort dialogs; four modes and direction remain independent, with pins first and legacy favorite/filter records inert.

- 各输入界面统一为贴底中英文键盘，支持UTF-8光标编辑、大小写、完整英文符号、密码显隐及局部灰阶刷新；TF可选词库增加两至四字全拼词组，缺失时保留基础单字输入。 / Unify input screens with a bottom-anchored Chinese/English keyboard, UTF-8 cursor editing, case/full ASCII symbols, secret reveal and partial grayscale updates; optional TF pack adds 2–4 character full-pinyin phrases with built-in character fallback.

- 移除书架样式设置及装饰，图书固定三行三列封面，封面下依次显示无数字阅读进度横条和书名；旧外观配置与备份不再改变陈列。
- 文档长按统一为「文档详情」浮动卡片，新增单篇清进度确认；取消文档星标、优先与筛选，旧记录兼容，不隐藏内容。
- 图书详情改为原书架上的浮动卡片，修复额外管理栏及翻页按钮；增加单本置顶/取消置顶，重启保留并纳入设置备份。
- 管理图书/管理文档统一列表与来源、排序、独立搜索栏；批量按钮下移，分页三键整屏居中。文档置顶仅保留单篇长按操作。
- 内容页导入改为排序，图书/文档独立支持名称、进度、加入日期和最近阅读；图书收藏优先与筛选融合进面板，偏好及图书首次时间纳入设置备份。文档增加批量管理与失败重试；Markdown阅读记录不再混入图书书架。
- 坚果云设置仅保留手动填写，移除TF配置导入和电脑配置下载；账号、应用密码和文件夹纳入设置备份与恢复，旧备份兼容。
- 文件页四个传输按钮取消边框，保留图标、文字和点击范围。
- 传输图标按原App标识重绘：坚果云仅保留核心坚果，微信读书入口使用经典微信双气泡和四眼，统一为黑白圆角线条。
- 文件页传输改为WiFi/热点、坚果云同步、微信读书、USB四颗图标加文字按钮；统一单色线条风格，坚果云取代首页同步入口，返回文件页；首页保留最近三篇同步文档。
- 修复设置分组标题多减80像素造成的错位；无线连接按WiFi、坚果云同步、蓝牙翻页器排列，坚果云进入独立配置页，其他分组与滚动范围统一推导。
- 整合上游rc83阅读、封面、EPUB/CSS、大图、文件管理、备份恢复、刷新与休眠改进，并加入微读及BLE翻页器。
- 保留坚果云、Markdown、四周热力图与最近同步文档；列表/代码缩进兼容新排版器。
- 底部使用上游四颗Lucide图标，保持无文字、80像素高及选中反黑；状态栏保持完整日期时间，加入BLE标志与电量有效性处理。
- 取消联网OTA，保留本地双槽升级；独立IF项目身份与Pico-IF-update.bin，首次安装走USB。
- 内建字体改为静态界面子集，完整TF字体及自选字体继续提供动态文字覆盖；程序可装入4MiB分区。
- 普通文件操作保护文档、附件与同步事务；文档删除和替换仍通过专用服务清理。
- 宿主增加rc83原生页面与隔离存储回归；微读/BLE模拟为演示，真机验收尚待进行。

## 2026-10-05 · Codex · 自定义开发版（基于0.3.3-rc58，未发布）

- 底部四栏导航改为仅图标，高度从120像素缩至80像素，保留黑底白图标选中态。
- 坚果云文章列表简化为日期与体积，移除创建/修改前缀，体积单位统一显示KB。
- 坚果云目录状态移至刷新按钮左侧，区分读取、成功、连接/账号/文件夹错误；失败保留上次完整列表。
- 修复坚果云无引号ETag被误判而禁用复选框的问题；普通文档下载增加版本与内容复核。
- 增加坚果云只读拉取：可修改PicoBox目录、手选MD/EPUB/TXT及插图，校验入库并支持中断恢复；首页增加同步入口与最近三篇文档。使用和边界见[坚果云拉取](CLOUD_SYNC.md)。
- 首页「阅读记录」改为四周热力图，横向MON到SUN，末行本周；移除外框、图例和角落日期，顶栏统一显示完整日期与时间；未读白底灰框、读过即灰阶实心，120分钟及以上保持深灰，今天有位置标记，未来日期弱化；标题右侧仅累计本周一至今的阅读时长。
- 首页、文件和设置根页去掉重复标题并上移内容；内容页保留图书/文档切换。底栏选中项使用黑底白字与白色Lucide图标；固件升级入口移入设置的阅读与设备分组，文件根目录每页增加至六项。
- 文档长按菜单增加置顶、星标和取消操作；支持星标筛选，置顶文档优先显示，同名更新保留标记，删除仍另确认。
- 内建黑体扩充常用汉字与标点；增加独立的标准黑体TF资源，自动补全系统动态标题，并用于未自选字体时的正文。保留用户字体选择；字体包来源与OFL见 `assets/fonts/README.md`。宿主回归与ESP-IDF v6.1默认配置编译已通过；真实账号和真机验收待完成。
## 2026-10-06 · Codex

- 固件 0.3.3-rc83：
  - 书架封面抽出与取消改用局部灰阶差分，只驱动变化的像素，减少点击时的黑闪。
  - 设置主页、蓝牙及扫描页滑动更早响应，一次至少移动三行；各设置列表仅刷新内容区，取消滑动时按次数强制黑白清屏，到边界不重复刷新。
  - 状态栏时间、电量百分比增至 28 像素，个性签名增至 26 像素；按实际字形与图标中心对齐，长签名避开两侧信息。
  - 修复蓝牙翻页器及扫描页面叠出设置资料卡。
  - 修复文件管理首次打开图片时重启；支持直接打开根目录或其他目录中的图片，并浏览同目录图片，保留灰阶层次。
  - WiFi 与热点传书网页新增“添加文件到当前目录”，支持根目录、多级目录、任意格式与空文件；保留原名称，同名覆盖需确认，失败保留原文件。
  - 系统字号上限提高到 200%，随重启及配置备份保留；合并屏幕 PMIC 的 VCOM 门控更新，重新开启 VCOM 后等待 2 毫秒再扫描。
  - 完整刷机包、TF 升级 Bin 和联网 OTA 使用同一固件与版本；基础包保留双槽升级、首次启动确认及异常回退能力。已通过产品配置编译和宿主回归，实际刷新观感与硬件门控效果仍需实机验证。

- 固件 0.3.3-rc82：联网检查发现新版本后直接显示“稍后 / 开始更新”，修复任务收尾后按钮仍显示“取消联网更新”的问题；下载进度至少间隔 5 秒且变化达到 5% 才更新，仅刷新百分比与进度条区域，不累计整页清残影。更新期间关闭 WiFi 省电并在结束后恢复；连接等待延长，短暂断网允许最多三次重连续传，核对续传范围、文件长度与完整 SHA256，失败保留原版本。阅读页返回键、书名与收藏图标统一视觉中心线，内建字体按实际字形边界居中。基础包、TF 升级 Bin 和联网清单同源发布，保留双槽回退及已有数据；已发布的版本下载地址继续保留，避免旧清单缓存导致更新文件失效。已通过产品配置编译、宿主回归和原生渲染核对，真实无线环境与墨水屏观感待验收。
- 在线刷机页在当前版本下显示更新时间，统一使用北京时间；后续打包自动更新记录。
- 固件 0.3.3-rc81（联网测试版）：修复 WiFi/热点选择页按下反馈误触发整页刷新、取消点击而无法进入传输页的问题；已保存 WiFi 时直接启动传输，未配网时进入网络选择。状态栏 WiFi、蓝牙图标使用与电池相同的黑色，稍微缩小并靠近电量百分比。所有圆形返回键外圈统一加深。
- 书架按下书籍向上抽出，取消触摸恢复；页码两侧新增对齐的上一页/下一页箭头，首末页相应箭头置灰。蓝牙翻页器上/左键上一页，下/右键下一页；支持已学习的原始按键，同一报告只执行一次。书架翻页复用局部刷新，各书架样式均生效。基础包与升级包仍使用兼容双槽分区，提供官网 HTTPS 联网更新与 TF 升级 Bin；实机联网升级及观感待用户验收。
- WiFi 连接页采用加深双层卡片边框、清晰分隔线和较大字号；已连接时提供断开按钮，断开保留凭据，传输中拒绝断开。阅读设置新增翻页模式：上下模式以正文高度三等分，上区上一页、中区切换全屏、下区下一页；普通及全屏阅读均生效，支持上下滑动翻页。左右模式保持原有规则，偏好随重启及配置备份恢复。
- 固件 0.3.3-rc80（本地验证版）：蓝牙翻页器移到 WiFi 下一行，状态栏加入 Lucide 蓝牙图标并支持与 WiFi 同时显示；按键学习主动响应，顶部显示「识别成功」，清理旧输入并修正带报告 ID 的键盘释放识别。网络分配前串行暂停蓝牙，防止同时初始化；保留内存门限，检查蓝牙任务创建结果，失败回收资源，网络退出后恢复蓝牙。修正 BOOT 行点击范围。
- 阅读「刷新设置」改为「阅读设置」，集中放置全屏沉浸、电源键翻页、关闭书内图片及长按圆圈键全刷；删除系统设置「阅读操作」。长按圆圈键默认回首页，开关开启后整屏全刷，并加入配置备份。普通阅读题头增加圆形返回键，返回进入书籍前的页面。首行缩进按实际字体字宽计算，并校正段首引号、括号的可见边缘。
- 固件 0.3.3-rc79（本地验证版）：合并 PR #3 的渐进式 JPEG 封面及比例裁剪、PR #4 的 BLE 蓝牙翻页器和大缓冲 PSRAM 分配。蓝牙设置、扫描及按键学习页按当前设计统一，修正滑动、返回与停止扫描；WiFi/微读/OTA 工作时暂停蓝牙以减少内部内存竞争。
- 设置新增“升级和恢复”分组：系统升级、保存与恢复、BOOT 刷机独立成行；文件管理移除 BOOT 按钮。系统升级支持已有 TF 卡升级和 HTTPS 联网 OTA：验证官方源、设备型号、版本、应用槽、完整大小、SHA256 与镜像，只写空闲槽，完整验证后才切换启动。官网发布工具同时生成全量基础包、TF Bin 与 OTA 清单，发布前验证基础包能力与分区兼容性；本地页面增加 Bin 下载，尚未发布新版在线固件。
- 微读同域完整响应复用 HTTPS 会话，清除旧请求鉴权头与回调；延长建连与无数据等待，临时断网允许重连和有界重试，避免逐章重复握手。真实账号下载和 BLE 设备配对仍需实机验证。
- 电量显示统一采用 PMU 软件油量表，优先读取带 CRC 与有效位的轻量快照，无有效读数显示未知，资料卡和状态栏使用相同取整。此修订不改变 PMU 电压或保护参数，实际电量误差仍需充放电记录验证。新增蓝牙开关加入配置备份，兼容旧备份。

- 固件 0.3.3-rc78（本地验证版）：微读返回键明确返回文件管理，书籍详情进入独立二级页，不再显示书架同步与退出登录；下载文件使用微信书架书名，不再追加书号。封面始终下载，与正文插图开关分离；封面获取失败会提示重试。微信书架增加跨页多选、全选本页及逐本批量下载，一次最多选择 1024 本，取消或离页会停止队列，已完成文件保留。保留 rc77 的目录字体、可读性与图片空白占位修复。已通过本机编译及主机回归，真实账号下载与实机操作仍待验证，未上传在线刷机页。
- 固件 0.3.3-rc77（本地验证版）：阅读目录全部使用当前系统字体，返回正文恢复独立的阅读字体；加深目录卡片及按钮边框，增大上页、下页、快翻十页和百分比跳转文字。排版跳过插图前后的空白段落、全角及零宽占位，减少多余空行和空白页，关闭图片时正文正常接续，保留原文定位。保留 rc76 的传书与微读功能；未上传在线刷机页。
- 固件 0.3.3-rc75（本地验证版）：补齐已确认的首页排版，题头与书架使用相同位置、字号和绘制方式，横线统一在同一高度；继续阅读区整体下移 40 像素，点击范围与封面局部刷新同步调整。近七天图表保持原布局。
- 固件 0.3.3-rc74（本地验证版）：采用 PR #2，从文件管理打开并保存进度的 TXT/EPUB 自动加入书架；管理页新增「移出书架」，保留文件及阅读进度，再次阅读自动上架。批量按钮改为两行三列；移出状态随 TF 卡配置备份恢复，兼容旧备份。保留 rc73 的 Lucide 图标。已通过产品配置编译与主机回归测试；实机显示和操作待验收。

## 2026-10-05 · DeepSeek Harness

- 统一采用 Lucide 图标：底栏、WiFi、返回键、阅读工具栏、设置、文件管理与电源弹窗使用同一套线条样式；已添加书签显示轮廓加勾。同步图标生成工具与许可声明。
- 书架收录读过的书：从文件管理打开并保存进度的 TXT/EPUB 可以位于 TF 卡任意位置，返回书架时自动补入；已删除或文件大小已变的记录不补入。管理页新增「移出书架」，只隐藏条目，文件和进度保留，再次打开重新上架；批量按钮改为两行三列。

## 2026-10-05 · Codex

- 固件 0.3.3-rc73（本地验证版）：完整采用 PR #1 的 Lucide 图标方案，尺寸、线宽和灰度与确认预览一致。已通过产品配置编译与主机测试；实机显示待验收。
- 固件 0.3.3-rc72：修复部分 EPUB 兼容性。
- 固件 0.3.3-rc71（本地验证版）：关闭书内图片时，排版跳过插图块并让前后正文接续，不再保留插图页或显示「此插图暂无法显示」占位提示；纯插图章节仍沿用跳过逻辑。尚待实机验证，未上传在线刷机页。
- 固件 0.3.3-rc70（本地验证版）：全屏阅读底部细进度条上移 4 像素，并同步调整独立刷新区域，避免翻页时正文刷新影响进度线。尚待实机视觉验收，未上传在线刷机页。
- 固件 0.3.3-rc69：修复票根锁屏遇到持续按键中断时可能停在静态画面的问题；浅睡期间定时补查电源键，睡眠连续失败时返回可操作页面。票根仅使用已有封面与元数据缓存，避免锁屏时解析大 EPUB；书架多级目录扫描改为固定栈占用，文件管理递归目录操作的路径与复制缓冲移到外部内存，降低重启风险。配置恢复先校验再替换旧阅读记录，并核对写回的 WiFi 凭据。阅读「刷新设置」增大文字并加深选项边框，字体列表长名称按卡片宽度截断。已通过产品配置构建和主机回归测试；仍待实机验证长时间锁屏、书架进入与配置恢复。详细说明见 [rc69 更新说明](RELEASE_NOTES_0.3.3-rc69.md)。
- 固件 0.3.3-rc68：将「封面与书脊」样式标为测试版、非正式版本；在线刷机固件汇总 rc59–rc68 的双槽升级、书架收藏、排版、壁纸、备份及 WiFi 内存优化。详细功能、验证范围与注意事项见 [rc68 更新说明](RELEASE_NOTES_0.3.3-rc68.md)。
- 固件 0.3.3-rc67（本地验证版）：书架封面和书脊收藏标记统一为黑色，深色背景增加贴合图标轮廓的白边。优化 WiFi 在线时打开图书的内存余量：开书前释放可重建的封面与预渲染缓存、按需启动预渲染，并清理损坏 EPUB 索引的临时分配；书架打开失败会显示原因。尚待实机联网上书验收，未上传在线刷机页。
- 固件 0.3.3-rc66（本地验证版）：TF 卡壁纸按原比例居中裁切铺满锁屏，横图和方图也能在解码器限制内显示；配置备份增加已保存的 WiFi 名称与密码，兼容旧备份，并提示妥善保管 TF 卡。设置页卡片边框与分隔线加深、加粗；所有书架样式都将收藏书排在前面，再按当前排序规则排列。含 rc65 的收藏标记白底修复。尚待实机视觉验收，未上传在线刷机页。
- 固件 0.3.3-rc65（本地验证版）：书架封面和书脊左上角的收藏标记去除纯白矩形底块，按封面局部灰度使用深色或浅色实心标记；阅读页标题旁的收藏标记保持原有深色样式。尚待实机视觉验收，未上传在线刷机页。
- 固件 0.3.3-rc64（本地验证版）：保存书签后图标完整填黑；配置备份新增每本书的阅读进度、阅读时长、书签、收藏和自定义书名，继续保存设备资料与状态栏签名，并兼容旧备份。阅读首行缩进不再叠加书籍原文自带的段首空格；修复书架管理页返回键、筛选点击区域与未选书时的操作提示。尚待实机视觉及 TF 卡恢复验收，未上传在线刷机页。
- 固件 0.3.3-rc63（本地验证版）：新设备的阅读行距默认改为滑块中档 130%，保留已有手动设置；普通阅读正文上缘适当下移、下缘延伸到页脚进度区前，全屏正文上缘增加留白、底部细线移近屏幕下沿，正文与刷新范围同步调整，减少页面下方留空。尚待实机视觉验收，未上传在线刷机页。
- 固件 0.3.3-rc62（本地验证版）：资料卡头像与圆角遮罩使用同一边界，并自动裁去明显的白色留边；阅读工具栏的书签在保存后显示可辨认的选中态，收藏图标的 V 形尾部完整填充，图标线宽与深浅统一。尚待实机视觉验收，未上传在线刷机页。
- 固件 0.3.3-rc61（本地验证版）：调整热点与同 WiFi 传书服务的启动顺序和内存占用，修复 `ESP_ERR_HTTPD_TASK` 导致网页无法启动；减少上传时的碎片写入、关闭传书期间的 WiFi 省电，并延长弱信号重连窗口。书架支持扫描 books 内的多级目录、收藏书籍和书脊样式；统一阅读字号与最近阅读排序，增加关闭书内图片选项。改善插画刷新、壁纸填充与灰阶、正文两侧对齐和全屏排版；修复设备名称与状态栏签名保存失败时无提示的问题，并对齐设置资料卡中的电量与编辑文字。尚待实机验收，未上传在线刷机页。

## 2026-10-04 · Codex

- 固件 0.3.3-rc60（本地 OTA 验证版）：作为 TF 卡升级包验证双槽切换、首次启动确认和异常自动回退；功能与 rc59 相同，版本号递增用于确认设备内升级成功。
- 固件 0.3.3-rc59（本地 OTA 基础版）：16 MB Flash 改为双应用分区，保留原 NVS 与内部存储地址；文件管理新增 TF 卡本地升级，可校验并安装根目录的 `Pico-update.bin`。升级只写空闲槽，完整性校验通过后才切换；新槽首次启动失败会自动回退。首次启用仍需通过电脑完整刷入本基础版。
- 固件 0.3.3-rc58：修复部分 EPUB 打开时设备自动重启的兼容问题；目录解析的大块临时数据改用外部内存。实机已验证可正常打开并翻页。同步发布 rc51–rc57 的目录、阅读、界面、锁屏及配置备份改进。
- 固件 0.3.3-rc57（仅本地构建）：设置主页恢复原行高并支持上下滑动，固定状态栏、标题和底栏；资料卡头像居中裁切到圆角遮罩，状态栏签名按屏幕中心对齐，输入法显示中文、英文小写和英文大写切换状态。首页模块边框、分隔线和书架横线加深；无封面书籍的第三种模板换成上深下浅的新样式并重建旧缓存。新增的设备资料、显示、睡眠和阅读选项随 TF 卡配置备份与恢复。
- 固件 0.3.3-rc56（仅本地构建）：壁纸与票根锁屏均在浅睡十分钟后转深睡；电源菜单可选彻底关机或先浅后深。修复全屏阅读底部进度线；设置新增首页强刷、设备名称与头像、状态栏签名；BOOT 入口移到文件管理。
- 固件 0.3.3-rc55（仅本地构建）：首页、书架、设置与文件管理切换改用完整 16 级灰阶表，每 3 次切换做一次同屏灰阶整理，保留每 12 次完整清残影；文件管理的卡片边框、列表分隔线与辅助文字加深、加粗或放大。阅读线样式与上下位置移入独立二级菜单；全屏翻页将最底部进度线单独差分，减少反复闪动。补齐 rc54 阅读线位置调节的固件实现。
- 固件 0.3.3-rc54（仅本地构建）：阅读线加深至双像素，可在字体设置中上下微调位置并随配置备份；全屏阅读扩展正文区域，屏幕底部增加细的全书进度线；字体设置同级卡片统一高度。刷新设置新增每 30 页全刷与「不强制全刷」，保留手动整屏全刷；旧配置仍可恢复。
- 固件 0.3.3-rc53（仅本地构建）：兼容部分 EPUB 对普通 ZIP 条目设置的扩展标志，修复文件被误判为不支持、无法打开的问题；仍核对压缩方式、文件结构和 CRC，并完成正文读取验证。
- 固件 0.3.3-rc52（仅本地构建）：TXT 和缺少有效封面的 EPUB 自动生成三种确定性灰阶封面，书架、首页与阅读票根共用同一封面缓存；书内有效封面继续优先显示。延续 rc51 的目录快翻、百分比跳转和 EPUB 目录识别修复。
- 固件 0.3.3-rc51（仅本地构建）：目录每次可快翻 10 页，新增百分比跳转；目录标题使用更清晰的固定字号。EPUB 的 NCX 目录缺项时补入 NAV 中可用的章节与同文件锚点，重复项保留 NCX 名称，并重建旧目录缓存。修复阅读排版在默认字间距下调节边距时变化不明显的问题。
- 固件 0.3.3-rc50：阅读正文插图直接使用解码后的灰阶，不再叠加深色增益与系统对比度；翻到插图页时用完整灰阶波形从白底呈现，保留更多暗部层次。系统对比度的首次默认值改为最低档 100%，已有手动保存的设置继续保留。
- 固件 0.3.3-rc49（并入 rc50）：图片页改用独立的完整灰阶波形，先清除上一画面，再从白底呈现原始灰阶，改善插画与照片的层次。阅读统计中的书签支持多选删除；文件管理长按文件或文件夹可重命名、复制、移动或删除，轻点保持打开；书架“管理”与“导入”入口改为当前设计风格。
- 固件 0.3.3-rc48（并入 rc50）：阅读正文按整字列居中，改善右侧留白明显更宽的问题；排版设置新增首行缩进 0／1／2／3 字，默认 2 字，并纳入 TF 卡配置备份与恢复。中文右标点与前字同排，避免标点单独出现在下一行开头或悬挂到右侧留白。

## 2026-10-03 · Codex

- 固件 0.3.3-rc47：修复全屏阅读时水波纹翻页误回退为默认效果；退出全屏后整页重绘章节与进度信息。系统设置新增 TF 卡配置备份与恢复，涵盖字体、排版、显示和阅读操作；恢复前校验文件并对缺失的外部资源安全回退。EPUB 清单与章节按实际数量分配内存，扩展到 8,192 项，并优化大书目录索引与打开速度；修复 1,546 章 EPUB 被旧的 1,024 章上限拒绝的问题。
- 固件 0.3.3-rc46：阅读线改为按字号与行距定位在相邻两行文字之间，并加深虚线和点线，避免线条贴近下方文字；网页刷机页自动读取刷机包版本，修复页面仍显示 rc42 的问题。
- 固件 0.3.3-rc45：修复首次无 TF 卡开机后插卡不会重新探测的问题；挂载完成时首页、书架和文件管理重新读取目录。拔出已挂载的卡仍须安全关闭旧文件并显式重挂，避免误写。
- 固件 0.3.3-rc44（预览构建，未刷机）：字体设置主面板只保留字号、阅读字体、晃动翻页和阅读线；边距、行距、段距和字间距集中到「排版设置」二级面板，保留原有数值与拖动行为。
- 固件 0.3.3-rc43（预览构建，未刷机）：阅读正文轻点中央切换全屏并重新排版；系统设置新增“阅读操作”，可选电源键短按下一页、长按锁屏及全屏隐藏状态栏。字体设置按参考图重排，正文默认首行缩进两字，字间距默认居中并可向两侧微调；新增段距和点击轮换的无／虚线／点线阅读线。
- 固件 0.3.3-rc42：设置页点击 Pico 设备卡片可进入固件升级页，选择“进入 BOOT 模式”后保存 TF 卡写入并重启到 ROM 下载模式；USB 读卡结束时重新将内部 USB PHY 交给串口/JTAG，供电脑再次识别和刷机。网页刷机指南补充 BOOT 模式入口与使用时机。
- 固件 0.3.3-rc41：阅读页底部只显示章节名，移除自动补上的章号；首页续读作者右侧不再显示章号。续读书名优先按当前字体实际宽度缩小字号完整显示，保持原布局位置。
- 固件 0.3.3-rc40：内建系统字体改为稍厚的思源黑体 Medium（500 字重），保持与阅读字体分离；锁屏壁纸选图增加整图预览、上下滑动换图和设定确认；书架样式预览改用无书名的通用封面；TF 卡挂载后按需建立 books、fonts、pictures；目录跳转后立即更新底部章节与百分比；EPUB 大图改用更省内存的渐进缩放解码，改善扉页插图显示。
- 固件 0.3.3-rc39：EPUB 首次打开目录时检查正文中的“第一章 / 第1章”等独立标题；识别到完整章节序列时优先据此生成目录并精确跳转，识别不完整时只校正对应标题并保留书内目录。过滤普通段落提及的章节字样，结果写入索引，后续直接读取。
- 固件 0.3.3-rc38：参照 CrossMux 将 EPUB 正文 spine 与 NCX/NAV 目录分开，保留同一 XHTML 中多个章节的标题与锚点；点击目录跳转到对应正文位置，目录当前项按条目高亮。旧 EPUB 目录索引自动重建；书前作者、出版社资料仍从目录中排除。
- 固件 0.3.3-rc37：首页继续阅读在最近打开的书籍变化后立即更新，复用封面缓存而不重复探测 TF 卡；从首页打开书籍直接显示阅读页，长按中键退出时返回首页。EPUB 目录优先采用书内导航，缺少导航时过滤书前作者、出版社、版权等资料页，阅读进度仍沿用原章节位置。
- 固件 0.3.3-rc36：阅读页刷新设置新增可持久化的「默认效果 / 水波纹效果」，升级后仍默认沿用原刷新规则。水波纹采用 16 条带、37 相错相 GL16，单次差分计算，沿逻辑翻页方向执行；周期全刷仍覆盖整屏。动画异常时重建前后帧基准，缺少相位或低内存时回退普通 GL16。原先移除方向动画的产品决定改为「默认关闭、用户可选」，阅读字体设置面板保持原样。
- 固件 0.3.3-rc35：放大状态栏时间、WiFi、电量百分比与电池图标，并统一垂直对齐；文件管理根目录的文件夹名称与图标居中对齐。
- 固件 0.3.3-rc34：实机验证发现网页上传书籍后写入阅读进度时会触发重启；传输服务任务栈改回内部内存，并在同 WiFi 模式下继续验证上传与目录操作。
- 固件 0.3.3-rc33：热点与同 WiFi 传书共用新版 TF 卡文件管理网页；新增手机锁屏壁纸裁剪，支持拖动位置与缩放，按 Pico 684 × 1216 像素导出 JPG、上传到 pictures 后自动设为壁纸锁屏。目录重命名后同步当前传书目录，防止本次会话的后续上传写向旧路径。

## 2026-10-02 · Codex

- 固件 0.3.3-rc32：热点传书网页改为 TF 卡目录浏览与管理，可逐层查看根目录、分页、新建文件夹、重命名、复制和删除文件或文件夹；书籍、字体、图片分别上传到 books、fonts、pictures。移除网页的图片对比等多余入口，热点限制单设备接入，传输时暂停设备页面交互与定时刷新。文件改名或删除时同步维护阅读进度、字体、壁纸和自选目录设置。
- 固件 0.3.3-rc31：USB 读卡页重排连接状态、存放目录与安全弹出步骤；修复连续写入时缓冲区覆盖和扇区偏移丢失，写卡失败会向电脑返回错误，USB 模式使用更保守的 TF 时钟。
- 固件 0.3.3-rc30：阅读设置刷新图标换成提供的图样，与其他工具图标统一中心和灰度；阅读页放大书名、章节及进度文字；状态栏文字固定字号并与 WiFi、电池对齐；首页统一细节左边距、七日标题基线并加深图表分隔线。
- 固件 0.3.3-rc29：首页按布局编辑器保存的画面重排，移除继续阅读白色卡片与深色按钮底框；封面、书名、作者、章节、进度和七日阅读标题对齐新坐标，柱形图继续显示真实阅读记录。
- 固件 0.3.3-rc28：首页改为继续阅读卡片与近七天阅读时长圆角柱形图，读取已有的每日阅读记录；首页只加载当前阅读封面，避免多本封面逐一刷新。状态栏的时间、WiFi、电量百分比和电池统一垂直中心线。
- 固件 0.3.3-rc27：WiFi/热点传书启动前释放字形缓存；成功的 WiFi 配置请求正常返回，重复文件等请求错误不再把无线服务显示为故障。上传中禁止切页打断文件。USB 读卡禁用主机弹出时的自动二次挂载，先断开主机并排空写入再退出；TF 卡卸载失败不再交给电脑接管。USB 传输缓冲区由 512 字节增至 8192 字节，入口先显示准备页。
- 固件 0.3.3-rc26：阅读目录改由独立页面模块绘制和处理点击，不再复用书架列表与旧局部翻页逻辑。目录使用新版浅灰底与白色圆角章节卡片；章节标题合并换行和异常空白、限制为单行并在超宽时截断，每页 7 节。增加显式翻页入口和章节选中态，目录长按中键不会进入旧示例菜单。
- 固件 0.3.3-rc25：阅读设置的刷新图标按预览改为清晰的粗线回环；阅读页底部进度条与章节、页码信息铺满内容宽度。系统默认使用内建思源黑体，移除“默认无衬线”名称；阅读和系统字体选择后返回设置页仍显示中文字体名称。首页题头改为“首页”，坐标与字号对齐书架页。
- 固件 0.3.3-rc24：阅读设置底栏第四项新增刷新设置，可手动整屏全刷，或选择每阅读 5、10、15 页整屏清残影一次，默认 15 页。文件管理首页直接提供 WiFi 传书、热点传书和 USB 读卡入口；书架「导入」进入文件管理，传输结束后返回文件管理并省去额外白屏。
- 固件 0.3.3-rc23：阅读翻页和周期清残影仅更新正文与底部进度区，顶部状态栏和书名保持稳定；进度条下方的章节信息从 15 像素增至 20 像素，并独立保留右侧页码与全书进度。
- 固件 0.3.3-rc22：联网后对时直接复用已连接的 WiFi，并在写入设备时钟后核对结果；配网列表和遗忘确认页的底栏恢复切换功能。首次刷入本版时将亚克力书架设为显示样式，此后保留手动选择。移除阅读翻页动画及其设置，字体设置恢复紧凑面板，普通翻页继续使用单次灰阶刷新。阅读目录改为独立单行卡片，标题测量与绘制使用相同字体以避免重叠；EPUB 3 目录兼容更多标记格式，目录缺失的正文标题在关闭书籍时写回索引。
- 固件 0.3.3-rc21：设置页和联网状态栏改用 UX v17 预览图同源的 WiFi 灰阶像素图形，保留圆润的双段弧线与水滴形底部；状态栏的图标位置和电池比例同步对齐参考稿。
- 固件 0.3.3-rc20：优化大 EPUB 的 ZIP 目录与流式解压，单个无关大资源不再阻止整本书打开；目录缺项时按需读取章节正文标题。阅读排版支持书内外部 CSS 的有界子集，修正中文左标点折行后的对齐宽度；插图识别补充惰性加载、SVG 图片标签与单图 SVG 包装，并解码图片路径中的实体。
- 固件 0.3.3-rc19：移除微信读书入口和在线阅读模块；底栏第四项改为“设置”，点击后直接进入设置页。同时移除尚未实现的蓝牙设置与 Calibre 传输入口。首次启动新版固件时清除旧版保存的微信读书登录凭据，保留本地书籍。

## 2026-10-01 · Codex

- 固件 0.3.3-rc18：撤销整页 8 相短 DU；系统页面切换改为 30 相 8 灰阶差分 GL16，每 12 次同步做一次完整 GC16 清残影，降低残影且不做延迟二次刷新。

- 固件 0.3.3-rc17：文件首页改为真实 TF 根目录卡片列表并直接提供文件操作；系统页面切换改为 8 相差分 DU，累计 20 次同步做一次 GC16 清残影，取消每次导航的明显灰阶整页刷新。
- 固件 0.3.3-rc16：把参考稿 S03 文件操作面板、S05 传输方式选择与 S06 浏览器二维码传输页写入固件；提高阅读字体选择、统计、书签和最近阅读面板的文字、边框与选中状态对比度，并统一状态栏 WiFi 图标。
- 固件 0.3.3-rc15：连续 DU 翻页由 8 段 6 相位缩短为 6 段 5 相位，减少约四分之一动画扫描；定稿阶段对变化像素使用加强差分 GL16，压实新文字并继续擦白旧文字，改善翻页后的新旧页叠影。
- 固件 0.3.3-rc14：区分默认翻页与翻页动画。默认翻页保持单次 GL16；动画档复用示例工程连续 DU 状态机，以 8 段方向性边界同步擦除旧页、写入新页，下一页从右向左、上一页从左向右，最后只补抗锯齿与插图灰阶，避免再次整页刷新。
- 固件 0.3.3-rc13：阅读翻页改为单次 GL16 灰阶差分刷新。下一页一次提交，页眉、正文、插画和页脚在同一遍刷新中完成，不再横向分段擦入；普通缓存未命中也使用 GL16，仍每 14 页用 GC16 清理残影。
- 固件 0.3.3-rc12：降低首页、书架、文件管理和应用之间切换时的刷新存在感。普通切换保持差分 GL16；局部按钮、菜单、封面和弹窗刷新不再累计整屏清残影次数，系统页清理周期延长到 40 次整页切换，减少频繁黑白闪动。阅读页仍独立保持每 14 页清残影。
- 固件 0.3.3-rc11：参考 KOReader 软件擦入动画重做阅读翻页。下一页从右向左、上一页从左向右；中间帧使用灰阶窄条刷新，末帧以 GL16 定稿整页，清除原快速 DU 动画在文字和抗锯齿边缘留下的大量残影。
- 固件 0.3.3-rc10：阅读页底部章节与进度信息改用独立固定字号，开合阅读设置后不再随正文或系统字号变化；字号略微缩小，并显示“第几章 + 章节名”。同时加入阅读翻页动画选项、图像灰阶抖动、票根锁屏封面背景、WiFi 连接驻留、目录排版和 EPUB 插画兼容修复，并减少常规系统页面的整屏刷新。
- 固件 0.3.3-rc9：修复阅读字体滑块拖动时白块遮住滑轨；扩大滑块局部刷新范围并改用灰阶刷新。首页封面、书架分页和目录分页改为内容区局部更新，减少整屏刷新。目录页移除旧底部入口并重新排版。修复微信读书 HTTPS 登录链接被二维码校验错误拒绝。书籍名称统一取文件名，文件管理新增打开、复制、重命名和删除操作，连接 WiFi 时状态栏显示无线标识。
- 固件 0.3.3-rc8：修复 WiFi 扫描出现 `ESP_ERR_NO_MEM`。扫描前释放可重建的字形缓存，扫描结果移至外部内存并限制为界面实际可显示的 16 个网络；调低单用户传书不需要的无线缓冲预留，并增加失败阶段和剩余内存诊断。
- 固件 0.3.3-rc7：重写设备端 WiFi 扫描生命周期。扫描建立标准 STA 接口，兼容目标机的 remote/hosted WiFi 后端；一次性读取并去重结果，短暂状态错误自动重试，覆盖中国 2.4 GHz 信道 1–13。设置入口直接进入独立配网页，开放网络可直接连接，失败状态显示原因并提供重试。
- 固件 0.3.3-rc5：重构设备端 WiFi 配网页面并修复无线模块重复初始化后失效；设置入口直接进入配网，连接状态与已保存网络可正常更新。
- 首页固定使用六本书的基础网格，不再跟随个性书架；封面集中解码后一次刷新，避免每出现一本书就整屏闪烁。书架样式精简为深色书轨、亚克力挡板和半透明书袋三种。
- 系统设置新增全局对比度；字号、边距、行距支持端点逐级微调，修复最小行距反而增大的问题。
- 长按电源键显示双圆形按钮的重启／关机菜单；关机执行主机彻底断电，短按继续进入所选票根或壁纸锁屏。
- 首页恢复为六本书与继续阅读布局，书名保持单行且最多八个字，并同步展示所选书架效果；书架页取消书名，数量与页码移到底部中央。TF 目录补充文件夹、文件图形和容量信息，WiFi 传书页移除重复的 USB 入口，设置中的 WiFi 直接进入配网。应用图标加粗到适合墨水屏的清晰线宽，字体、书架与锁屏选项统一使用浅灰选中态。
- 底栏应用四宫格下移以统一视觉中心；应用页保留圆角外框，内部微信读书与设置改用和底栏一致的极简细线图标。
- 书架标题右侧新增「管理」并与「导入」并排，直接进入批量管理；应用页移除重复的图片、传输和图书管理入口，仅保留微信读书与设置。
- 系统二级页面共用的圆形返回键缩小，保留原触控热区，兼顾视觉比例和点击容错。
- 修复 TF 卡全目录浏览的分类计数越界；文件夹使用独立探测并优先排序，进入根目录后可以继续逐层浏览。
- 阅读设置补齐实际交互：字号、边距和行距可拖动并在松手后统一重排；阅读字体超过九个时可上下翻页；阅读统计的“阅读明细”和“最近30天”进入真实数据页面。
- 阅读页顶部恢复显示当前书名并移除圆形返回键及其隐藏热区；修正新版阅读工具栏仍误用旧按钮编号的问题，目录、书签、阅读统计和字体设置分别执行对应功能。
- 字体设置面板补齐可点击的字号、页边距、行距、阅读字体和晃动翻页控制，弹层使用各自命中区域，不再与底部工具栏重叠。
- 系统字体与阅读正文字体完全分离；首次进入产品界面前再次接管已挂载的 TF 系统字体，书名和系统控件不再跟随阅读字体。字体列表用浅灰底标记当前项。
- 首页与书架按内容版本、目录和 TF 挂载状态缓存扫描结果与封面，仅在导入、删除、换目录或存储状态变化后重扫。
- EPUB 插图改为读取文件签名识别 JPEG/PNG，兼容扩展名缺失或错误的图片；提高图片容量上限和浅色插画对比度。
- 阅读翻页取消延迟二次刷新；系统页面切换改用灰阶页刷，传输状态只刷新局部区域，减少整屏闪烁和等待。
- 状态栏使用圆角电池、左侧百分比、充电闪电和满电填充；应用页改为四列圆角图标，设置与各二级页统一返回、卡片间距及更清晰的系统字号。
- 文件管理显示 TF 目录并支持自选书籍/字体目录；USB 读卡直接进入挂载流程。票根与自选图片归入锁屏样式。
- 修复继续阅读书名尾部 `=This`、长书名截断、书架透明挡板辨识度及旧示例页面残留入口。

## 2026-09-30 · Codex

- 书架新增第四种半透明书袋样式，样式选择页使用四种实际书架首行的缩略图；票根锁屏在阅读中保留当前正文为背景，其他页面使用灰阶斜格纹。状态栏在充电时显示闪电标识。
- 应用页增加微信读书入口，目前支持已保存 WiFi 下的扫码登录、云端书架同步和退出登录；书籍缓存与本机阅读仍在开发中，尚未作为完整功能交付。
- 系统页面三颗触控键改为返回／首页／返回；阅读正文继续使用翻页与中键设置。系统小字约放大 1.2 倍，阅读正文大小不变。文字边缘、图标与分割线加深；书籍封面、插图、图片和票根壁纸提高灰阶对比度。
- 首页改为紧凑的继续阅读卡、近七天实测阅读时长与柱状图、书架摘要和四本最近阅读；书架提供默认网格、深色书轨、亚克力挡板三种样式，选项保存在设备上。
- 应用页改为浅色九宫格，框线加深并换用 Pico 灰阶图标；设置页改为卡片分组和较醒目的灰色图标，字号与间距集中在一个设置页。
- 亚克力书架挡板增加灰阶模糊和更明显的半透明覆盖，样式选择页共用同一绘制效果。状态栏使用圆角电池并在左侧显示百分比，系统界面字号略增。
- 书架切页后复用已扫描书目和封面，在传书、USB 退出或存储状态变化后重扫。重新生成内建字体子集，补齐当前界面文字；移除打开书籍时底部临时加载提示。
- 产品界面统一使用 Pico 名称。书架仅显示导入书籍，每页九本。底栏第四项改为应用，集中放置图片、传输、图书管理和设置。
- 本机书名编辑加入可点击定位、左右移动的插入光标，可在书名中间插入或删除文字。设置改为分组列表，加入 WiFi、蓝牙和日期时间入口。
- 手动设时与 WiFi 对时写入 PMU；开机读取 PMU 时钟恢复系统时间。WiFi 对时使用已保存网络，完成后关闭无线连接。

## 2026-09-29 · Codex

- 系统界面改用独立内建的 Noto Sans SC Regular 子集（OFL-1.1）；阅读正文仍可选择其他字体。修复书架设置入口的残留重绘与旧设置页代码。
- 设置页增加本机日期时间编辑（北京时间 UTC+8），保存后同步系统时间和 PMU；EPUB 章节题头使用目录标题，不再把正文前置引言当作章节名。
- 首页封面缓存在 PSRAM，返回首页时按路径、文件大小与修改时间复用，书籍顺序变化也可复用。
- 底部四栏图标改为细线风格：首页房屋、书架斜立书脊、文件夹与设置宫格。
- 首页阅读热力图改为最近 30 个自然日，使用实际阅读时长；设备时钟未同步时不显示虚构的日期数据。
- 加入首页、书架、文件管理、设置四栏导航；文件页集中书籍、图片、字体和 USB/Wi-Fi 传输入口。跨页面与进入阅读时执行整屏刷新。
- EPUB 章节第一页单独显示章节题头；书名改为本机拼音候选输入与保存，无需打开网页。阅读字体入口直接进入 TF 卡字体目录。
- 预览图使用苹方；固件保留可分发的无衬线后备字体，支持从 TF 卡加载兼容 TTF/OTF 文件，未随固件分发苹果字体。
- 固件 0.3.2：书架封面下只显示书名。首次打开书架或滑到未缓存的页面时先显示书架，再逐本补齐封面；生成的缩略图保存在 TF 卡隐藏目录，后续开机和翻页直接读取，换书后自动更新。
- 修正开机时误导性的「初始化内置存储」提示；既有内置分区仍按正常流程挂载，不会在每次开机格式化。字号和间距重排只测量字宽，减少额外的进度保存和字号二次刷屏；间距变化先快速刷新，闲置后整理灰阶。

## 2026-09-28 · Codex

- 固件 0.3.1：阅读页进度条改为圆角并移除外伸章节刻度；书架继续阅读区增加最近一本的封面、章节与页码信息。
- 票根锁屏上下使用裁纸缺口，背景由最近阅读的 EPUB 封面生成灰阶壁纸；无内嵌封面的书使用书名占位背景。

- 固件 0.3.0：书架移除底部翻页与菜单，改用左右滑动；顶部「设置」整合图书管理、图片和传输。
- 图书详情加入手动编辑书名入口；WiFi 网页可编辑 `book`、`books` 和内置图书的显示书名，独立保存而不改 EPUB 或进度。
- 票根锁屏显示最近阅读书籍、封面、进度和实测阅读统计；WiFi 网页同步设备时间以启用今日统计，时钟无效时明确提示。

- 主菜单收敛为书架、图片显示、传输；书架优先读取 EPUB 的书名、作者，显示封面和继续阅读入口，进入书架不再自动跳到正文。
- EPUB 正文支持 JPEG/PNG 图片独立成页；阅读设置增加字号、行距、段距和扩展字体。普通翻页改为快速差分，闲置后灰阶整理，周期整屏清残影。
- 传输页增加 USB 读卡模式，安全弹出后恢复 TF 卡本机挂载；USB 活跃时暂停本机卡访问和锁屏。
- 固件版本 0.2.0 已使用 DIO/80 MHz 写入 ESP32-S3，哈希验证通过，启动日志确认 SD 卡挂载与书架扫描。
- 增加图片对比页：内置灰阶测试图，读取 TF 卡 `pictures`/`images` 下的 JPG/PNG，并通过传书网页上传图片；图片切换时整屏灰阶刷新。
- 阅读中键单击进入页面设置，长按回书架；阅读页移除右下角返回图标；书架与字体列表忽略 macOS 的隐藏辅助文件。
- 书架同时扫描 TF 卡根目录的 `book` 与 `books` 文件夹，兼容已放入单数目录的书籍，传书仍保存到 `books`。
- 图书书架改为每页六本的封面网格；自动从 EPUB 2/3 的 OPF 声明提取 JPEG/PNG 封面，生成电子墨水屏灰阶缩略图，缺失时显示书名占位封面。
- 阅读工具栏加入宋体、黑体、楷体快捷切换，字体从 TF 卡 `fonts` 目录读取；附带三种开源中文字体。
- 提供合并固件镜像与基于 ESP Web Tools 的本地 Chrome 刷机页面。

## 2026-09-27 · UNSaWEN

- 图书阅读：支持 TF 卡或内置存储的 UTF-8/GBK TXT 与纯文本 EPUB，目录、逐书续读、字号、手势翻页及默认关闭的实验晃动翻页。
  Read UTF-8/GBK TXT and text-only EPUB from TF or internal storage, with a TOC, per-book resume, font sizes, gestures and optional experimental shake-to-turn.
- 图书管理：增加拼音/首字母/英文搜索、来源筛选、名称/最近阅读排序、详情，以及分别确认的单本/批量删除和清进度。
  Add pinyin/initials/English search, source filters, name/recent sorting, details and separately confirmed single/batch deletion or progress reset.
- WiFi 传书：支持设备热点和已有网络、触屏/网页配网、连接与网址二维码；网页管理当前存储，支持确认替换、取消和重试；停止后返回进入前的位置。
  Transfer over the device hotspot or an existing network, with touchscreen/web provisioning and connection/URL QR codes. Manage current storage in the browser, confirm replacements, cancel or retry uploads, and return to the entry location on stop.
- 可靠性：处理保存失败与部分成功重试、中文文件名和覆盖中断恢复；修复显示欠载后相位队列残留导致的死锁；检测 TF 失效后停止相关消费者并回退字体，插回后需显式重挂。
  Handle save failures, partial-operation retries, Chinese filenames and interrupted replacements. Fix a display queue deadlock after underrun; stop affected consumers and fall back fonts on TF loss, requiring explicit remount after reinsertion.
