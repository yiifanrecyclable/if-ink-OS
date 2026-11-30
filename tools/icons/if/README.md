# IF service icons / IF 服务图标

`nutstore.svg` traces the core nut silhouette and diagonal seam from the [Nutstore official logo](https://www.jianguoyun.com/static/images/logo.png), omitting the cloud and wordmark. `weread.svg` uses the classic overlapping chat bubbles and four eyes from the [WeChat app publisher icon](https://play.google.com/store/apps/details?hl=en_US&id=com.tencent.mm), as requested for the WeRead entry. Neither SVG embeds the original raster image; both are monochrome redraws on a 24-unit canvas with 2-unit rounded strokes.

坚果云保留原图斜放的坚果、果帽分界线和短柄，果实沿倾斜轴调整为对称轮廓，去掉云；微信使用原App的左上大泡泡、右下小泡泡、四只眼睛与左右尾巴。两者统一为单色圆角线条，原产品图标、品牌名称及商标归各自权利人所有；重绘和色彩简化不改变原权利归属，不将品牌图形本身声明为Apache开源资产。

`usb.svg` is a plug-shaped monochrome redraw of the user's reference, using the same 24-unit canvas and 2-unit strokes. It replaces the USB branching symbol for the “USB连接” entry. The reference's striped background is omitted.
`usb.svg` 按用户提供的 USB 插头范例重绘，采用同样的24单位画布和2单位描边，用于“USB连接”，省略范例背景斜纹。

The Apps grid uses the nut-and-cloud emblem from the official Nutstore logo, cropped before the wordmark and converted to 16-level grayscale. Regenerate it with `python3 tools/prepare_nutstore_app_icon.py build/brand-reference/nutstore-logo.png`. / 应用九宫格截取坚果云官方 Logo 的坚果与云朵部分并转为 16 阶灰度。生成命令见上。

The Apps grid also uses the artwork below. Each PNG is cropped to its alpha bounds, resized proportionally, and composited on white in 16-level grayscale. / 应用页还使用下列图标，从透明边界裁切后等比缩小，转换为白底 16 阶灰度。

| Entry / 入口 | Source / 素材来源 |
| --- | --- |
| Storage Management / 存储卡管理 | [Freeicons.io folder PNG](https://pics.freeicons.io/uploads/icons/png/5305092381537355854-512.png) |
| File Transfer / 文件传输 | [Grayscale retouch](transfer-app-gray.png) of the [Freeicons.io device transfer PNG](https://pics.freeicons.io/uploads/icons/png/5815230531639643555-512.png) |
| Digital Beads / 数字拼豆 | [Overlapping grayscale beads](beads-app-gray.png) / 原创灰度拼豆图标 |

Regenerate with `python3 tools/prepare_file_app_icons.py storage.png`. The generator checks the input hashes and centers the transfer artwork at 86 px in its 96 px tile. The Freeicons.io PNGs carry no embedded creator metadata. Rights remain with the source creators. / 生成器核对输入文件的摘要，将文件传输图标按 86 像素居中绘制于 96 像素画布。Freeicons.io 直链 PNG 未附作者元数据，原图权利归原作者所有。

`tools/gen_ui_icons.py` generates the same 4bpp masks as for Lucide. It supports filled eye dots only for the custom service icons. WiFi remains unchanged Lucide ISC artwork. Source raster references are kept in ignored `build/brand-reference/` for local design review only.

`folder-image.svg` uses the existing Lucide folder contour as the sole outer frame, with the image's sun and mountain strokes inside, without a nested photo frame. It is an ISC-derived composite, with the Lucide attribution retained in tools/icons/lucide/LICENSE. / 图片文件夹图标仅保留文件夹外框，内部融入太阳和山形，不再嵌套照片方框，保留ISC署名。
