# EVA 在线开发版 2.0.0-dev 验证记录

下表记录 2026-12-16 至 12-17（Asia/Shanghai）首次上板前的 Ubuntu 主机验证。空白整包只用于本地校验。后续固件、真机双平台登录与实播、主机复测及未通过项见[12 月 17 日真机记录](HARDWARE_TEST_20261217.md)。参见[逐项修复记录与风险边界](EVA_ONLINE_FIXES.md)。

## 这次能确认的结果

| 项目 | 结果 | 证据与边界 |
| --- | --- | --- |
| ESP-IDF 5.5.4 | 通过 | 隔离目录 `build_online` 与新建的 `build_online_checked` 均完成 build、size。IDF 安装为源码包，没有 .git，版本工具从源码读出 5.5.4。无 C 编译警告。 |
| 镜像校验 | 两份通过 | 分区 MD5、布局、应用 SHA-256 尾部、芯片和 Flash 容量、版本与关键链接符号。未链接旧台站查表、FAT 挂载和 LVGL 渲染入口。 |
| 新版 C 主机程序 | 21 通过，0 失败 | 直绘、DMA 超时、Wi-Fi 调度、导航、城市、播放顺序与歌词、播放与收藏流程、双平台适配、请求解析、会话、二维码图片、封面、下载及音频策略。主机用替身提供部分 HTTP、时钟、音频输出和 NVS。 |
| Python 回归 | 54 通过，0 失败 | 7 项在线版打包测试和 47 项既有回归。10 条既有 Pillow 弃用警告。不能据此使用旧版打包流程。 |
| JavaScript | 4 通过，0 失败 | 新热点页实际脚本在 Node 模拟页面和请求环境中验证开放网络、字节限制、特殊字符、提交拒绝和连接中断。另外 3 个为历史回归。 |
| 导航压力 | 通过 | 5 万个固定种子的混合事件，包含按键、取消和请求成败。另用 Zig cc 的未定义行为检查复跑，无异常。未模拟实际并发调度或 ADC 电压。 |
| 实网电台 | 南通 3/3 复测通过 | de1 目录读取超时，自动切换 de2。固件 C 解析器读取 401 字节目录，经济、生活、交通广播各取 16,384 字节 audio/mpeg，FFmpeg 均解出 PCM。这里只证明取样时本机可连接解码。 |
| 实网电台 | 拉萨 0/1 | 两次从 de1 取得 144 字节目录，拉萨综合广播的音频连接均超时，未验证其可播性。 |
| 本地空白整包 | 通过 | 在 `build_online_checked/package` 生成 8,388,608 字节镜像，整包 SHA-256 为 `2584105550703b80b58f0512e19814ac8721ea1a88b74414d87dc18c09a72e97`。独立回读校验通过。 |
| 设备画面 | 主机抽样 6 张 | `build_online/preview.png` 为真实绘制代码配合本地测试数据生成的 240×320 画面，含主页、歌词、城市、电台、设置及配网。设计总览在 `build_eva_ui/index.html`。字形与原 LVGL 模拟稿有细微差异，尚未逐屏实机确认。 |

本轮主构建 `build_online/FoloToy-AI-Passport.bin` 为 4,405,136 字节，分区余 2,934,896 字节。SHA-256 为 `30356b033be5544c2a07a0b3efe3c97c6afa76b6a100493f5ad13b25639fcddb`。新目录 `build_online_checked` 同尺寸，应用 SHA-256 为 `7334f8e484aeb5acd21744656b76baf1a5c7ac4efac7e67a4d9927c02b733a3f`，整包取自该目录。静态链接 DRAM 余 181,602 字节。运行时还要支付 Wi-Fi、TLS、解码器、任务栈和缓存开销，需记录真实最小空闲堆和最大连续块。构建目录不同，重新构建应重新取摘要。

## 已接入的路径与限制

- 保留 NERV 启动、启动音和屏保。首页上下键左右轮换单个图标，OK 进入，双击 OK 返回，长按 OK 进入设置。设置首项返回主页，音频停稳后切换功能。播放和普通列表长按上下调音量。设备使用 2 块 240×10 RGB565 缓冲共 9,600 字节，先选择更新区域，按块校验后只发送变化块。仅时间变化时计算 4 块。等待 DMA 最长 80 ms，超时保留在途缓冲。主机验证迟到回调、拒收恢复和局刷全绘逐像素一致性。主机没有测量真实 SPI 或 DMA 性能。
- 网易云和 QQ 音乐分开登录、保存会话和播放模式。网易云歌单每页 20 个，QQ 音乐最多显示 20 个，歌曲每页 8 首。三行歌词向上滚动。歌词上限 8 KiB，封面或歌词失败允许继续播放。首帧成功后再按内存余量请求歌词和封面，内部堆不足 48 KiB 或最大块不足 16 KiB 时可跳过。浏览或编辑期间遇到曲终，返回播放页后再切歌。见[新版实测和未通过项](EVA_MEDIA_RETEST.md)。
- 随机队列每首占 6 字节。单队列预算 32 KiB，对应 5,461 首，已测上限和超限拒绝。3,000 首连续三轮覆盖、回退和首尾防重复通过。首个 PCM 输出前失败不前移，重试同一目标。无权播放时提示换歌，由用户返回选曲。同规模重新选歌复用队列，已验证 5,461 首连续重选和断流重试保留历史。
- 网络检测单独标记各入口的 HTTP 结果，上下可查看两个平台的最近业务记录。只有 2xx 显示入口可达。实际业务分登录、歌单、歌曲及音频处理，部分临时错误重试一次。已覆盖 HTTP 503、分页失败回退、授权失败及启动失败。仍缺反馈设备真实出错时的业务响应，无法确认所有历史拉取故障的原因。
- 本地只有 392 个地名索引，不带任何预置台。输入完整首字母缩写并选城市，按中文名检索 Radio Browser，名称匹配可能漏台或误归属。每页最多 6 条，按 UUID 或相同 URL 去重，播放页可直接跨页换台。双击上管理收藏。收藏 24 条，最近 12 条，进入电台时联网可恢复最近成功收听项。模拟存储测试覆盖重建 UI 后读取、排序、满额、重复、删除、读写失败和损坏记录。真实掉电持久性留待实机。
- 设备端可直接配网。热点模式使用随机 8 位 WPA2 密码，最多一台手机，5 分钟超时。网页从热点 IP 访问，提交后退出热点再尝试连接。配置和会话保存在设备 Flash，当前未启用存储加密。备份和原始日志须留在本地，避免共享凭据。

## 本机复测

先按[资源说明](ASSET_PREPARATION.md)准备有使用权的本地字库、NERV 和启动音。在线资源另需 `assets/fonts/radio-source.otf`、Pillow 与 fontTools。以下为本机示意，先按本机实际安装设置 `IDF_TOOLS_PATH`、构建工具的 PATH 和库路径，再加载 IDF 环境。仅验证，无写设备操作。

```bash
export IDF_TOOLS_PATH="$HOME/.espressif"
export PATH="$HOME/.local/share/eva-dev-tools/usr/bin:$PWD/.venv/bin:$PATH"
export LD_LIBRARY_PATH="$HOME/.local/share/eva-dev-tools/usr/lib/x86_64-linux-gnu"
source "$HOME/.espressif/esp-idf-v5.5.4/export.sh"
idf.py --version
.venv/bin/python tools/prepare_online.py
.venv/bin/python tools/idf_linux.py -B build_online build size
.venv/bin/python tools/check_online_build.py build_online
# 可选，生成本机验证包，写入将清除用户数据
.venv/bin/python tools/package_online.py build_online
(cd build_online/package && sha256sum -c SHA256SUMS)
export ZIG="$HOME/code/folotoy-wangyiyun/.local-backup/hotspot-tools/ziglang/zig"
bash tools/test_online.sh
PATH="$PWD/build_online/host:$PATH" .venv/bin/python -m pytest -q tests
for script in tests/*.js; do node "$script" || break; done
.venv/bin/python tools/probe_online_radio.py 南通
git diff --check
```

本机没有系统 cc 或 gcc，C 程序使用 Zig 0.17.0 的 cc 模式，旧测试使用本机 `build_online/host/gcc` 转接同一编译器。其他设备可用原生 GCC 并取消 ZIG。C 测试还需 IDF 的 cJSON 和主机 mbedcrypto，默认目录为 `~/.local/share/netease-host/usr`，可设置 MBED_ROOT。电台取样需要外网和 FFmpeg。测试生成物、应用、字库与截图仅留本机忽略目录。

## 真机验收顺序

1. 先只读确认串口、芯片、8 MiB 容量、现有分区和特殊保留区。备份整片 Flash 并校验可恢复性。核实迁移覆盖范围和用户授权后再写入。旧 2 MiB 应用区不能单刷新应用。新 factory 从 `0x10000` 到 `0x70ffff`，新 eva_data 从 `0x710000` 到 `0x7fffff`，都会占用旧 FAT。NVS 和 PHY 偏移维持原值。不要自动擦除整片或套用旧完整镜像。
2. 首次启动核对版本、屏幕方向、RGB565 颜色、字形、NERV、启动音、电量、三键与屏保。检查首次按键仅唤醒、音量连调、长 OK、菜单返回、重启偏好。
3. 跑设备端和手机端配网，覆盖错误密码、热点超时、取消、路由器重启、重连、校时与网络检测。
4. 两平台分别扫码、确认、重启恢复、跨平台切换、退出单个账号。用合法账号验证歌单、分页、权限、歌词对时、缺图、连续换曲、断网、失败重试和随机回退。只记录脱敏的阶段、状态码与内存指标。
5. 从空收藏开始，测试 SZ 同缩写选择、NT 实播、无结果、换台、收藏、取消、掉电恢复、最近收听、目录故障及地址失效。测连续收听和弱网重连。
6. 反复在音乐、电台与设置之间切换，记录最大连续块、最小空闲堆、栈余量、首帧耗时、DMA 完成、按键反馈、音频欠载及长期稳定性。对照已确认总览与原版听感，分别记录通过和未通过项。
