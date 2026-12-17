# FoloToy EVA 音乐播放器

## 在线版 2.0.0

[首次配网与使用方法](docs/USER_GUIDE.zh_CN.md) · [更新日志](docs/CHANGELOG.md) · [文档索引](docs/README.md) · [English](README.md)

![主页、歌词与电台的布局示意](docs/EVA_SCREEN_GUIDE.svg)

**首次使用**　主页选「设置 → 网络设置 → 热点配网」，手机连接屏幕显示的 `EVA-PLAYER-XXXX` 并输入本次热点密码。打开 [http://192.168.4.1/](http://192.168.4.1/)，填写家中的 2.4 GHz Wi-Fi 名称和对应密码，点击「保存并连接」。设备显示「已连接 Wi-Fi」后返回主页。也可以选择「设备配网」，用按键输入密码。

「听歌」用对应平台 App 扫码登录，选歌单后选歌。「电台 → 搜索城市」输入完整拼音首字母，例如南通 NT，选「完成」后选城市和电台。

[完整固件与校验记录](docs/RELEASING.md)适用于 ESP32-C3、8 MiB Flash。整包从 `0x0` 写入，**会清除配网、登录、收藏、设置和旧曲库**。2.0.0 已完成本机构建与镜像校验，以下真机记录来自 2.0.0-dev。

播放时按可用内存额外缓存最多 20 KiB 压缩音频。随机切歌后快速回退可复用上一页曲目信息。QQ 音乐暂停后切换歌单，内存紧张时会分批读取歌曲。弱网仍可能停顿，详见[缓冲与切歌真机复测](docs/EVA_BUFFER_RETEST.md)。

QQ 音乐没有专辑图时，若歌曲详情提供歌手照片，封面区会标注 `ARTIST`。电台播放遇到断流时，部分蜻蜓电台可自动尝试同台低码率线路，可能需要重新缓冲。见[封面与弱网实测](docs/EVA_STREAM_RETEST.md)。

网易云歌单每页 20 个，到列表末尾选「下一页」或「上一页」，按 OK 翻页。浏览别页时原歌单继续播放。QQ 音乐仍最多显示 20 个歌单。两平台每页 8 首歌。播放页在音频起播后加载歌词和封面，三行歌词随进度向上滚动，长句自动换行。详见[本轮真机复测](docs/EVA_MEDIA_RETEST.md)。

适用于 FoloToy AI Passport（ESP32-C3、8 MiB）。开机进入单图标主页，上下键左右切换听歌、电台、设置，OK 进入，双击 OK 返回，长按 OK 打开系统设置。播放页长按上下调音量。听歌支持网易云和 QQ 音乐，直接显示歌词。电台没有预置台，用城市拼音首字母搜索，播放时双击上收藏或取消收藏。

备好原有本地素材后，在本机依次运行 `.venv/bin/python tools/prepare_online.py` 和 `.venv/bin/python tools/idf_linux.py -B build_online build size`。见[本机验证与真机验收](docs/EVA_ONLINE_TEST.md)。**新分区占用旧曲库空间。须先备份，禁止在旧分区上单刷新版应用或套用旧打包步骤。**

新版主机测试入口为 `bash tools/test_online.sh`。实机自动化、普通固件和未通过项见[12 月 17 日真机记录](docs/HARDWARE_TEST_20261217.md)。本机空白整包使用 `tools/package_online.py`，整包写入会清空用户数据。见[审阅修复与打包边界](docs/EVA_ONLINE_FIXES.md)。

[第三方许可](NOTICE.md) · [开发与回归](CONTRIBUTING.md) · [1.x 本地播放器历史说明](docs/history/README.zh_CN.md)
