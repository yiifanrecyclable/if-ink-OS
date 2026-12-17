# IF service icons / IF 服务图标

`nutstore.svg` traces the core nut silhouette and diagonal seam from the [Nutstore official logo](https://www.jianguoyun.com/static/images/logo.png), omitting the cloud and wordmark. `weread.svg` uses the classic overlapping chat bubbles and four eyes from the [WeChat app publisher icon](https://play.google.com/store/apps/details?hl=en_US&id=com.tencent.mm), as requested for the WeRead entry. Neither SVG embeds the original raster image; both are monochrome redraws on a 24-unit canvas with 2-unit rounded strokes.

坚果云保留原图斜放的坚果、果帽分界线和短柄，果实沿倾斜轴调整为对称轮廓，去掉云；微信使用原App的左上大泡泡、右下小泡泡、四只眼睛与左右尾巴。两者统一为单色圆角线条，原产品图标、品牌名称及商标归各自权利人所有；重绘和色彩简化不改变原权利归属，不将品牌图形本身声明为Apache开源资产。

`usb.svg` is a plug-shaped monochrome redraw of the user's reference, using the same 24-unit canvas and 2-unit strokes. It replaces the USB branching symbol for the “USB连接” entry. The reference's striped background is omitted.
`usb.svg` 按用户提供的 USB 插头范例重绘，采用同样的24单位画布和2单位描边，用于“USB连接”，省略范例背景斜纹。

The Apps grid uses the approved nut-and-cloud line icon in `nutstore-app-final.png`; its contour strokes were thinned for the 96px display size. The Nutstore brand mark remains the property of its rights holder. Regenerate it with `python3 tools/prepare_nutstore_app_icon.py tools/icons/if/nutstore-app-final.png`. / 应用九宫格使用 `nutstore-app-final.png` 中定稿的坚果与云朵线稿，并为96像素显示尺寸适当减细了轮廓线；坚果云品牌图形仍归其权利人所有。

The OneDrive mark uses the approved outline with both crossing seams. The packer creates a 96 px app icon and a 32 px Settings icon. Within each size the outline and two lighter seams share one stroke width. Rebuild both with `python3 tools/prepare_onedrive_app_icon.py`. The OneDrive mark is Microsoft property. / OneDrive 使用定稿的双斜线轮廓。打包脚本生成 96 像素的应用图标和 32 像素的设置图标。每个尺寸内，轮廓和两条浅色斜线均使用相同线宽。OneDrive 图形归 Microsoft 所有。

The Apps grid uses the approved artwork below. All five app icons share the same bold, rounded black line style. The beads icon uses a 3-by-3 grid with a slightly thinner outer ring and white center holes. Row-major beads 1, 3, 5 and 9 are unfilled; 2, 4, 6 and 8 use 4/16 gray, and 7 uses 8/16 gray. Its artwork is rendered at 90% of the 96px tile's content size. Each PNG is cropped to visible artwork and composited on white in 16-level grayscale. / 应用页使用以下定稿图标。五枚图标统一采用粗实、圆润的黑色线条风格；数字拼豆为3×3排列，外圈线条略细并保留白色中心孔。按从左上到右下编号，第1、3、5、9颗不填色；第2、4、6、8颗为4/16灰度，第7颗为8/16灰度。拼豆图案在96像素图标格内按90%尺寸呈现。PNG 按可见图案裁切，并合成为白底16阶灰度。

| Entry / 入口 | Source / 素材来源 |
| --- | --- |
| Storage Management / 存储卡管理 | [storage-app-final.png](storage-app-final.png) |
| File Transfer / 文件传输 | [transfer-app-final.png](transfer-app-final.png) |
| Dictionary / 字典 | [dictionary-app-final.png](dictionary-app-final.png) |
| Nutstore / 坚果云同步 | [nutstore-app-final.png](nutstore-app-final.png) |
| Digital Beads / 数字拼豆 | [beads-app-final.png](beads-app-final.png) |
| OneDrive Sync / OneDrive 同步 | [onedrive-outline.png](onedrive-outline.png) |

Regenerate the beads artwork with `python3 tools/redraw_beads_app_icon.py`, then regenerate storage, transfer, dictionary and beads in the packed header with `python3 tools/prepare_file_app_icons.py tools/icons/if/storage-app-final.png tools/icons/if/transfer-app-final.png tools/icons/if/dictionary-app-final.png`. Both generators check input hashes. Regenerate Nutstore with the command above. The app page applies a small optical right shift to the transfer and dictionary tiles. `transfer-app-gray.png` and `beads-app-gray.png` are legacy references and are no longer used in the app grid. / 先运行 `python3 tools/redraw_beads_app_icon.py` 生成拼豆图案，再运行 `python3 tools/prepare_file_app_icons.py tools/icons/if/storage-app-final.png tools/icons/if/transfer-app-final.png tools/icons/if/dictionary-app-final.png` 更新打包资源头文件。生成器会核对输入摘要。坚果云使用上方命令单独生成；应用页对文件传输和字典图标做了少量向右光学补偿。`transfer-app-gray.png` 和 `beads-app-gray.png` 是旧版参考，不再用于应用页。

The legacy `transfer-app-gray.png` was adapted from the [Freeicons.io device transfer PNG](https://pics.freeicons.io/uploads/icons/png/5815230531639643555-512.png); it remains here only as an unused reference. / 旧版 `transfer-app-gray.png` 源自 Freeicons.io 设备传输图，仅作为未使用的历史参考保留。

`tools/gen_ui_icons.py` generates the same 4bpp masks as for Lucide. It supports filled eye dots only for the custom service icons. WiFi remains unchanged Lucide ISC artwork. Source raster references are kept in ignored `build/brand-reference/` for local design review only.

`folder-image.svg` uses the existing Lucide folder contour as the sole outer frame, with the image's sun and mountain strokes inside, without a nested photo frame. It is an ISC-derived composite, with the Lucide attribution retained in tools/icons/lucide/LICENSE. / 图片文件夹图标仅保留文件夹外框，内部融入太阳和山形，不再嵌套照片方框，保留ISC署名。
