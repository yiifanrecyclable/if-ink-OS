# 阅读操作

竖屏阅读默认左、中、右三个等宽点击区域：左侧上一页，右侧下一页，中间打开阅读控制面板。更多 → 基础操作可选择上、中、下分区（高度30%、20%、50%），分别为上一页、面板、下一页；两种模式以缩略图选择，图书与文档共用并持久保存，操作示例同步显示实际分区。圆键短按打开或关闭面板，长按返回首页；左右实体键在正文中翻页，在多页控制列表中翻列表页。电源键使用锁屏操作。Markdown图片仍可点开查看，长图按住上下拖动。

阅读面板展开后正文变淡，面板顶边增加与主导航同宽的细渐变阴影；关闭恢复原色，拖动控件不会累加淡化。中间第二个按钮依次切换常规布局、普通全屏、沉浸全屏，显示当前状态并保持面板展开。普通全屏保留状态栏和底部细进度线。竖屏沉浸全屏隐藏状态栏并保留细进度线。三种布局按图书和文档分别保存，更多中不再单独提供沉浸开关。 / Opening controls fades the prose and adds a narrow shadow without compounding during drags. Cycle three persistent layouts while keeping controls open. Fullscreen retains the progress strip. Immersive mode hides the status bar, and landscape immersive mode also hides the progress strip.

图书可在「版式」切换横屏及单栏／双栏。阅读状态栏使用统一的系统字体和字号。横屏状态栏有签名时，签名和书名靠近中央短竖线分列两侧。签名为空时书名居中。普通全屏缩小进度线以上的留白，沉浸全屏只显示正文并利用屏底。切换版式后按原阅读位置重排。横屏阅读会随持握方向自动转向。换手后让一条长边略高于另一条，稳定后正文、面板和触控区一起转向。平放和触摸操作期间保持当前方向。翻页和快捷手势均以看到的画面为准。横屏触控随实体键一侧自动镜像。靠实体键的三分之一屏宽为操作区，从上到下依次为上一页／面板／下一页（30%／25%／45%）；其余区域轻点无动作。实体键上键翻上一页，下键翻下一页。更多 → 基础操作显示当前方向的示意图。控制面板在实体键一侧，另一侧保留淡化正文或显示所选子页。面板文字和图标按原比例绘制。目录、书签、字体与手势等多页列表用底部箭头翻页，版式分为方向与排版、间距两页。圆键关闭整个面板。

图书和 Markdown 共用阅读字体。系统判为纯英文时优先使用英文阅读字体并禁用竖排。升级后沿用原图书字体，旧文档字体设置保留供回退。Markdown 正文字号与三级标题字号使用独立的文档字号设置，纯英文文档显示 H1、H2、H3。页边距、间距、缩进、阅读线以及全屏模式按内容类别分别存储。
Books and Markdown use the same reading face. English-only content uses the English preference when set and disables vertical text. Upgrades keep the existing book font settings and retain the old Markdown values for rollback. Markdown retains its own body and heading sizes. English-only documents show H1, H2 and H3 in typography previews. Margins, spacing, indentation, guides and fullscreen are saved separately for books and documents.

「文字 → 英文断词」默认开启，图书与文档共用。开启时只在长度适中、两端各至少保留三个字母的普通单词内添加行尾连字符。标题、代码、撇号缩写、网址及带数字的词不添加连字符。关闭后整词优先移到下一行，比完整行还宽的内容按能放下的字符兜底换行。合成字符不计入续读位置。
The shared English hyphenation setting is on by default in Text. Insert a line-end hyphen only within eligible words with at least three letters on either side. Skip headings, code, contractions, links and digit-containing words. When off, move whole words to the next line, splitting oversized tokens only to keep them readable. Resume offsets remain source offsets.

主面板顶部以横线分隔正文，显示阅读进度、本次阅读时长、翻页次数和章节页数。拖动圆形进度滑块时预览目标百分比，松手后按整本书进度跳转，取消拖动不改变阅读位置。下方横排退出书籍、阅读布局、添加书签／取消书签、立刻刷新四个两行文字按钮；第三个按钮对当前页操作，按书签状态切换名称，操作后保持面板展开。全屏状态在同类内容和重启后继续使用，随配置备份恢复。底部固定目录、书签、文字、版式、更多五个入口，以图标上方短粗线指示当前页，其中底部书签按钮打开书签列表，不添加或移除当前页书签。进度条下方的章节页数左对齐；目录、书签或进度跳转后，同一行右端出现小字“返回跳转前”，点击返回原位置，不另增面板高度。关闭目录或控制面板不改变阅读位置。

目录、字体、书签和设置使用系统文字及白底分割列表，行高和每页数量随字号调整。横屏图书、竖屏图书与文档的字体选单共用字体名称字号和行高，每页行数按可用高度计算。阅读字体、正文及Markdown标题字号独立于系统字体。调整字体、字号和版式保留当前文字位置；分页变化时回到包含原文字偏移的页。页边距按8～60像素逐像素调整，不凑整字行宽，也不与字间距联动；段距按0～75%逐1%调整。图书统一使用阅读设置的段距，EPUB 自带的段前段后边距和 TXT 段落之间的连续空行都不会额外撑开正文。所有滑块均在松手提交，短拖、长按后拖动同样有效；加减按钮仅调整一档。

阅读线采用可直接点击的无、虚线、点线预览列表；位置减号、当前数值、加号横向分开，点数值不会改变位置。

每本书或文档可保留 96 条书签。旧书签在第一次增删时迁移，并保留旧格式副本供降级读取。降级后修改的是旧副本，重新升级会读取新格式记录。 / A book or document holds 96 bookmarks. The first edit migrates earlier bookmarks and retains the legacy copy for downgrades. An older firmware edits the legacy copy. Upgrading again reads the newer record.

拖动进度、字号和版式滑块时只绘制变化的控件区域，保留现有正文；松手后再执行跳转或重排。目录百分比滑块也使用区域更新，短拖及长按后拖动均可用，取消恢复拖动前数值，确认后才切换目录页。系统和阅读字体保留两套独立缓存，避免来回切换时反复读卡；字形位图总预算仍为1.5MiB，系统字体不额外整表映射。拔卡或进入USB存储时释放两套卡上字体资源。 / Slider previews repaint only dynamic controls and retain prose until release. TOC dragging also uses local updates, supports holds and restores its original value on cancellation; confirmation changes the TOC page. Two bounded font contexts avoid repeated card loads while retaining a combined 1.5MiB glyph budget, without whole-table mapping for the UI context. Card removal and USB storage purge both faces.

在更多 → 快捷手势中，可分别绑定单指四向滑动、长按正文、双指轻点、双指捏合/张开，共8种手势。四个双指方向滑动已移除。手势列表和候选操作各占一页，手势及已设功能同一行左右对齐；旧配置中的双指方向绑定在载入时清空。所有快捷操作默认不启用。每个非空功能只允许一个手势，选择功能时右侧注明已绑定的手势；先解除原绑定才能更换，旧配置重复项只保留第一项。旧版上下点击翻页、圆键长按强刷、电源键翻页设置不改变新的固定操作。可选动作包括上一页、下一页、目录、书签、阅读面板、全屏、增减字号、添加/移除当前位置书签、清残影；这些操作另有点击或实体键入口。

双指操作等全部手指离开后只执行一次。捏合/张开绑定字号后，每次改变一档，Markdown正文和标题按比例缩放并限制到各自有效范围。取消、锁屏或切换面板会丢弃本次手势，不在剩余单指抬起时补触发点击。书签删除需单独确认。

首次打开尚未提示过的图书或文档时显示操作示例。关闭后同一内容不再提示；“在每本书开始时显示”默认选中，取消后停止在新内容首次打开时弹出；可从更多中重新打开并勾选恢复。更多 → 操作示例始终可以重新打开，示例以朱自清《荷塘月色》开篇为淡色底图，显示当前方向的实际触控区域。竖屏示例在页脚上方显示实体键说明。勾选项与关闭按钮位于左下角，和常规阅读的进度条同高，整行留空给控件。横屏用竖线明确区分实体键侧触控区与其余区域。示例隐藏进度条，点示意区不会触发翻页。从更多进入时，关闭后回到更多；首次打开书籍或文档时自动出现的示例，关闭后进入正文。快捷设置和全局显示偏好随配置备份保存；逐内容已提示标记留在设备上。旧版配置备份可恢复，缺少快捷设置的备份保留当前快捷设置。

模拟器可直接检查控制界面及单指操作。网页下方的模拟阅读快捷手势工具按已保存的绑定执行动作，不代替真机双点触控识别测试。双指动作及触控误触表现仍需实体设备验收。

English: Default columns or optional 30/20/50 rows tap previous/controls/next; the circle toggles controls, a hold goes Home, and power locks. Controls combine statistics with TOC/bookmarks/type/layout/more and preserve the reading anchor through reflow. The minimum margin is 8 px. Eight optional one/two-contact shortcuts start unbound; directional two-finger swipes are retired. Fullscreen persists separately for books and documents, margins use independent pixels and paragraph spacing uses one-percent steps. EPUB paragraph margins and extra blank lines between TXT paragraphs do not add to the selected book paragraph spacing. Shortcuts and action choices fit single pages. The guide keeps a bezel inset. Shortcuts commit once on release; pinch size changes scale Markdown headings proportionally. Raise one long edge slightly above the other to rotate during landscape reading. While flat or touching the device, the current orientation is retained. Retain physical/page-button access, confirm bookmark deletion and offer per-content help with a global opt-out. Back up shortcuts and opt-out with legacy compatibility. Native preview checks control actions; hardware multitouch still needs device acceptance.

示例文字：朱自清《荷塘月色》（1927）开篇，简体转写。原作来源：[维基文库](https://zh.wikisource.org/wiki/荷塘月色)，页面标为公有领域。齿轮使用 [Lucide settings](https://github.com/lucide-icons/lucide/blob/main/icons/settings.svg)，沿用项目 Lucide 许可说明。

底层预绘以文字行或Markdown表格块为可停止单元；推屏结束后交还字体锁，未完成目标页可继续绘制，排版代次变化后游标失效。空闲工作使用软预算，不承诺复杂表格在固定毫秒内完成。EPUB目录标题和锚点使用稳定块池，索引采用不含指针的独立固定宽度格式，旧索引自动重建，正文与进度不变。图片分配不足时优先回收可重建字形/下一页缓存；保留系统和阅读字体上下文。刷新后释放像素驱动并对短暂控制通信失败重试，保留现有IF波形、清残影周期和首页强刷，睡眠前同步关闭。

English: Prefetch yields at row/table-block boundaries and validates layout generations. Idle work has a soft budget. EPUB labels use stable pools and pointer-free versioned cache records; old indexes rebuild without changing prose/progress. Images can reclaim rebuildable glyph/page caches. Release pixel drive after output and retry transient failures while preserving IF waveforms and cleanup policy; finalize before sleep.
