# 图文横幅 / Photo banner

首页长按组件 A 或 B 的图文横幅进入编辑。顶部按原尺寸 684 × 320 显示草稿，右下角标出正在编辑的组件。通过预览下方的「背景／文字」切换，点右端 ✓ 保存，点 × 取消，两者都会回到首页。A、B 各自保存设置。

Long-press a photo banner on Home to edit that slot. The 684 × 320 preview stays at the top and marks the active slot in the lower-right corner. Switch between Background and Text below it. Use ✓ to save or × to cancel and return to Home. Each slot retains its own settings.

- **背景 / Background**　将宽高比在 3:2 至 3:1 之间的 PNG 或 JPEG 放入 `pictures/banner pic`，单图上限为 2 MiB。缩略图两列排列，和最终横幅使用相同的 684 × 320 居中裁剪构图。第一页的「无」可以关闭背景图。点击后立即预览，选中缩略图加粗描边。旧卡缺少新目录时从旧横幅目录选图。
- **文字 / Text**　可独立开关，内容最多四行。使用字体行打开字体选择，字号行以 2 px 为单位调节 48–120 px。水平对齐提供左、中、右、两端四种图标。上下箭头每次移动 8 px，移至边界时按实际文字高度贴边。中间横线恢复居中。
- **保存 / Save**　保存时校验实际折行和高度，图文横幅设置随配置备份，图片文件单独存放在 TF 卡。不可读的背景图仍可在编辑里改选其他图片或「无」。

The Background tab shows two thumbnails per row. It accepts PNG or JPEG images with an aspect ratio from 3:2 to 3:1, up to 2 MiB. The thumbnails and the final banner share the same 684 × 320 centered framing. The first tile disables the image. The Text tab provides a separate size control, four horizontal alignments and 8 px vertical steps. The middle position button centers the text. Configuration backups include banner preferences. Back up the image files on TF separately.

## 内置素材 / Bundled artwork

TF 卡就绪后，固件校验并安装 `pictures/banner pic/思考大猩猩.png`，保留同名已有文件及老卡已保存的背景路径。

The firmware verifies and installs `pictures/banner pic/思考大猩猩.png` once the card is ready. Existing files and saved background paths are preserved.
