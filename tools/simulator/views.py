# SPDX-License-Identifier: Apache-2.0
"""IF Edition / rc83 view inventory. Native entries invoke production C drawing."""
VIEWS = {}
def add(key, label, group, native, aux=0, mask=0):
    VIEWS[key] = dict(id=key, label=label, group=group, native=native, aux=aux, mask=mask)

add('baseline-home','首页','主界面','baseline-home')
add('upgrade-splash','在线升级启动页','启动与锁屏','upgrade-splash')
add('settings-31','横幅背景','设置子页','settings-31')
add('documents','内容 · 文档','主界面','book-8')
add('book-0','内容 · 图书','主界面','book-0')
add('book-intro','阅读前导页','阅读','book-10')
add('files-home','应用','主界面','files-0',aux=-1)
add('reading-excerpts','阅读摘录','应用','book-9')
add('settings-0','设置','主界面','settings-0')
add('cloud-sync','坚果云同步','同步','cloud-0')
add('onedrive-sync','OneDrive','同步','onedrive-0')
add('settings-36','OneDrive','设置子页','settings-36')
add('settings-38','蓝牙翻页器','设置子页','settings-38')
add('settings-40','默认文件夹','设置子页','settings-40')
add('settings-42','时区','设置子页','settings-42')
add('settings-43','时区 · 城市列表','设置子页','settings-43')
add('settings-44','固定 UTC 偏移','设置子页','settings-44')
for n,name in enumerate(('WiFi','日期与时间','手动设置时间',None,'系统文字',None,None,None,'锁屏壁纸','预览壁纸','保存与恢复','本地升级','BOOT刷机','关机与休眠',None,None,None,None,'文字编辑','坚果云同步'),1):
    if name is None:continue
    add(f'settings-{n}',name,'设置子页',f'settings-{n}')
for key,name,native,mask in (
 ('reader','正文','book-1',0),('reader-fullscreen','全屏正文','book-1',100),
 ('reader-tools','阅读控制面板','book-1',1),('reader-font','字体与字号','book-1',2),
 ('reader-layout','排版设置','book-1',3),('reader-rule','阅读线','book-1',4),
 ('reader-md-sizes','文档标题与正文','book-1',11),('reader-font-picker','选择字体','book-1',5),
 ('reader-bookmarks','书签','book-1',7),
 ('reader-refresh','更多阅读设置','book-1',9),('reader-toc','目录','book-2',0),
 ('reader-toc-jump','目录 · 跳转','book-2',1)):
    add(key,name,'阅读',native,mask=mask)
for key,name,view,mask in (
 ('book-details','图书详情',3,0),('book-search','搜索',6,0),('book-edit','编辑书名',7,0)):
    add(key,name,'内容管理',f'book-{view}',mask=mask)
for key,name,view,folder in (
 ('files-overview','存储卡管理',7,-1),
 ('files-books','书籍目录',0,0),('files-pictures','图片目录',0,1),
 ('files-fonts','字体目录',0,2),('files-card','TF 卡目录',0,3),
 ('files-actions','文件操作',1,0),('files-rename','重命名',2,0),
 ('files-move','移动文件',3,3),('files-font-preview','字体预览',5,2),
 ('files-batch','书籍批量操作',6,0)):
    add(key,name,'文件管理',f'files-{view}',aux=folder)
for key,name,view,mode in (
 ('transfer-methods','文件传输',0,0),('transfer-wifi','WiFi 传书',1,1),
 ('transfer-hotspot','热点传书',1,0),('transfer-networks','选择无线网络',2,1),
 ('transfer-password','输入网络密码',3,1)):
    add(key,name,'传输',f'transfer-{view}',aux=mode)
add('transfer-usb','USB 读卡','传输','transfer-1',aux=2)
add('image-list','图片列表','图片','image-0')
add('image-view','查看图片','图片','image-1')
for key,name in (('menu','系统菜单'),('power','电源菜单'),('shutdown','关机画面'),('restart','重启画面')):
    add(key,name,'系统',key)
for key,name in (('loading','启动画面'),('lock-default','默认锁屏'),('lock-wallpaper','壁纸锁屏'),('lock-reading','阅读锁屏')):
    add(key,name,'系统',key)
add('home','自定义首页原型','新功能原型','home')
add('cloud','坚果云目录示例','新功能原型','cloud')
add('shelf','同步 MD 列表','新功能原型','shelf')

# 首页格言复用生产输入界面。/ Home quotes reuse the production input editor.
add("home-quote","图文横幅 A","设置子页","settings-21")
add("home-quote-b","图文横幅 B","设置子页","settings-47")
add("settings-45","首页组件A","设置子页","settings-45")
add("settings-46","首页组件B","设置子页","settings-46")

add("settings-22","首页文字字体","设置子页","settings-22")
add("settings-23","首页文字编辑","设置子页","settings-23")

add("settings-24","电池管理","设置子页","settings-24")


add("settings-26","自动休眠","设置子页","settings-26")

add("reader-shortcuts","阅读快捷操作","阅读","book-1",mask=12)
add("reader-binding","选择快捷操作","阅读","book-1",mask=13)
add("reader-guide","阅读操作示例","阅读","book-1",mask=14)
add("reader-basic","基础操作","阅读","book-1",mask=15)

add("settings-27","固件信息","设置子页","settings-27")
add("settings-39","反馈与支持","设置子页","settings-39")

add("settings-28","在线升级","设置子页","settings-28")

# 保留设置来源，避免返回路径被传书页覆盖。/ Preserve the settings origin independently from upload provisioning.
add("wifi-settings","无线网络设置","设置子页","transfer-2",aux=3)
add("wifi-settings-password","无线网络密码","设置子页","transfer-3",aux=3)

add("settings-29","轮播文件夹","设置子页","settings-29")
add("settings-30","固定壁纸","设置子页","settings-30")

add('cyber-beads','数字拼豆 · Cyber Beads','应用','cyber-beads')

add("dictionary-app","词典","应用","dictionary-app")
add("settings-34","离线词典","设置子页","settings-34")
add("settings-35","输入法","设置子页","settings-35")
