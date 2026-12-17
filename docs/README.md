# EVA 随身听文档

**2.0.0 在线版 · 2026-12-18**　[首次配网与操作](USER_GUIDE.zh_CN.md) · [中文项目说明](../README.zh_CN.md) · [English](../README.md) · [更新日志](CHANGELOG.md)

| 需要做什么 | 从哪里开始 |
| --- | --- |
| 首次安装或从 1.x 迁移 | [完整镜像、校验与数据清除范围](RELEASING.md)。先备份，禁止向 1.x 分区单刷在线应用。 |
| 搜台、换台、收藏 | [电台目录与限制](EVA_RADIO.md) |
| 编译或维护 | [素材准备](ASSET_PREPARATION.md) · [架构](../ARCHITECTURE.md) · [硬件指南](AI_HARDWARE_DEVELOPMENT_GUIDE.md) · [测试步骤](../CONTRIBUTING.md) |
| 复核外观和迁移决策 | [布局参考](EVA_SCREEN_GUIDE.svg) · [设计方案与模拟器](EVA_ONLINE_PLAYER.md#模拟器审图) · [迁移审阅](EVA_MIGRATION_REVIEW.md) · [修复记录](EVA_ONLINE_FIXES.md) |
| 整理源码 | [工程规则](../AGENTS.md) · [Git 范围](GIT_RULES.md) · [素材与依赖许可](../NOTICE.md) · [城市数据许可](AreaCity-LICENSE.txt) |

## 如何解读验证结果

2.0.0 普通版完成主机回归、构建和本地空白整包校验，未刷入真机。设备最后回读的是 **2.0.0-dev 普通版**。串口自动化使用单独的测试固件。弱网电台持续播放仍需实测。

1. [最初的主机测试与迁移清单](EVA_ONLINE_TEST.md)
2. [12 月 17 日登录与播放验证](HARDWARE_TEST_20261217.md)
3. [封面、歌词与网易云分页](EVA_MEDIA_RETEST.md)
4. [随机切歌、歌手照片与电台线路](EVA_STREAM_RETEST.md)
5. [缓冲、暂停跨歌单、弱网及 12 月 18 日设备交接](EVA_BUFFER_RETEST.md)

## 1.x 历史档案

[中文说明](history/README.zh_CN.md) · [English](history/README.md) · [旧架构](history/ARCHITECTURE.md) · [旧硬件指南](history/AI_HARDWARE_DEVELOPMENT_GUIDE.md) · [固定电台](history/EVA_RADIO.md) · [素材](history/ASSET_PREPARATION.md) · [音频](history/AUDIO.md) · [构建与验证](history/CONTRIBUTING.md) · [历史交付](history/RELEASING.md)

历史真机记录按原日期保留，见 [10 月 30 日](HARDWARE_TEST_20261030.md)、[11 月 1 日](HARDWARE_TEST_20261101.md)、[11 月 3 日](HARDWARE_TEST_20261103.md)。
