# 离线词典

全新安装时，首页的「选择词典」打开离线词典页，也可选择「稍后」。该页面位于「设置 → 系统与设备 → 离线词典」，列出四本可下载的词典。可勾选多本下载，已安装的词典显示灰色勾选。下载时每本显示独立进度，当前下载项的百分比显示在语向与体积右侧，达到 100% 后消失。每增加 5 个百分点只刷新当前词典的进度区域。下载包通过大小和 SHA-256 校验后，以词典名称写入 TF 卡的 `dictionaries` 目录。查词不需要联网。

从「应用 → 词典」也可自由输入中英文词语。输入后点「查词」会匹配完整词条并按词头语言选择默认词典。点结果页上的词头可修改输入，点词典名称可切换到同语言的其他已装词典。长释义用底部箭头或 KEY1、KEY3 翻页。查词页通过 × 或 KEY2 返回应用页。缺少对应词库时，可从结果页进入离线词典安装。

在 EPUB、TXT 或 Markdown 的横排阅读页长按中英文文字。Markdown 的标题、正文和表格使用同一套查词卡片。英文按单词查找，中文在点中的字附近找最长匹配，最多四个汉字。「长按正文查词」默认启用，可在阅读快捷手势里关闭。查词时选区反色高亮，卡片上方的两组箭头分别调整左右边界。卡片按内容收紧并避开选区，长释义可用底部箭头翻页。

在下载页点已安装词典右侧的「默认」，可分别指定英文词和中文词的词典。默认包暂时不可用时，优先使用同一词头语言的翻译词典，其次是同语种词典。释义卡右上角显示当前词典名称，点按可在符合词头语言的词典间轮换，切换只影响本次查词。

可把自制 `.ifdict` 文件直接放进 TF 卡的 `dictionaries` 目录。在阅读查词卡或「应用 → 词典」的结果页点击词典名，可以在符合词头语言的词典间轮换，其中包括自制词典。文件名用于显示和保存选择，因此同一语言方向可以有多本词典。

## 下载词典来源

| 文件名 | 方向与来源 | 索引词头 |
| --- | --- | --- |
| `ECDICT.ifdict` | 英→中，[ECDICT](https://github.com/skywind3000/ECDICT)，MIT | 755,977 |
| `CC-CEDICT.ifdict` | 中→英，[CC-CEDICT](https://www.mdbg.net/chinese/dictionary?page=cc-cedict)，CC BY-SA 4.0 | 187,858 |
| `IF简明中文词典.ifdict` | 中→中，[中文维基词典](https://zh.wiktionary.org/)释义，经 Kaikki/Wiktextract 和 LinguPengu 整理，拼音来自 CC-CEDICT，CC BY-SA 4.0 | 91,079 |
| `Princeton WordNet 3.0.ifdict` | 英→英，[Princeton WordNet 3.0](https://wordnet.princeton.edu/)，[WordNet License](https://wordnet.princeton.edu/license-and-commercial-use)，读音来自 ECDICT | 150,256 |

索引词头包含可查的简繁或拼写变体。IF简明中文词典使用 OpenCC 将词头及释义转换为简体，保留繁体查询别名，合并同形词义及其读音。下载目录中的 `NOTICE.txt` 和词典尾部附有署名、许可和加工说明。

简体单字会列出 CC-CEDICT 中对应的去重读音。繁体查询优先保留该字形的读音，例如「發」读 fā，「髮」读 fà。若 TF 卡上已有旧词典，退出查词后，将新版同名文件替换到 `dictionaries/IF简明中文词典.ifdict`。

## 自制词典

在[网页转换器](https://ifink.revcloud.top/dictionary/)选择一组 StarDict 文件或 UTF-8 TSV，生成 `.ifdict` 后放进 TF 卡的 `dictionaries` 目录。转换在浏览器内完成。

TSV 每行两列，第一列词头、第二列释义。释义可用字面量 `\n` 表示换行。英文词头可含词内撇号或连字符。中文词头用一至四个汉字。通过转换工具生成文件。

```sh
python3 tools/build_ifdict.py words.tsv 'My Dictionary.ifdict' --source-language en --target-language zh
```

格式版本 2 的前 20 字节依次是八字节标识 `IFDICT2\0`、小端 uint32 词条数、小端 uint32 文件总长、两字节词头语言和两字节释义语言。语言使用小写两字母代码，如 `en`、`zh`。索引从偏移 20 开始，每项八字节，由两个小端 uint32 记录数据偏移和长度。词条按词头 UTF-8 字节排序，每条数据是规范化词头、一个制表符和释义。词头小于 92 字节，释义不超过 1023 字节，整包最多 64 MiB、100 万条。旧测试版格式需要用源数据重新生成。

## 生成四本下载词典

使用 `tools/build_dictionary_catalog.py` 转换 ECDICT、CC-CEDICT、LinguPengu 汉语释义和 Princeton WordNet 3.0。运行 `--help` 可查看各数据源的输入参数。使用 `--zh-native` 时，生成环境需安装官方 Python 包 `opencc==1.1.9`。汉语包也可用 `--zh-stardict` 配 `--zh-notice` 导入具有适当许可的 StarDict 原始数据。生成器同时输出四本词典、来源说明、`SHA256SUMS` 和固件资源头文件。发布下载资源时，按资源头文件中的地址将包放到相应的 SHA-256 前 12 位目录下。

下载包可在词条数据末尾附上 UTF-8 许可说明，末尾十二字节为八字节标识 `IFATTR1\0` 和小端 uint32 说明长度。说明随词典分发，查词仍使用原来的索引。
