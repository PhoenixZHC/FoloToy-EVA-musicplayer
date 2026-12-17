# 2.0.0 源码提交范围

## 公开内容

提交构建描述、`sdkconfig.defaults`、分区表、BSP、在线播放组件、主程序、配网页源码、测试、生成工具和脱敏文档。城市索引 `main/eva_cities.inc` 与 [AreaCity 授权](AreaCity-LICENSE.txt) 一起维护。布局示意使用可审阅的 SVG。保留 1.x 源码及测试以便追溯，生效的应用文件清单见 [main/CMakeLists.txt](../main/CMakeLists.txt)。

## 仅留本机

- `release/`、完整镜像、应用 BIN、分区读回、设备备份、串口日志、账号会话、配网数据、二维码及真实播放地址。
- 歌曲、录音、生成音频、预置曲库、字体、字形、`main/online_assets/`、旧版网页头文件及包含这些素材的预览。
- `build/`、`build_*/`、`managed_components/`、`dependencies.lock`、本机 sdkconfig、虚拟环境、测试缓存和可执行文件。
- `CONTEXT.md`、`docs/superpowers/`、`本机留存/` 和 `待清理/`。整理时保持源路径清单，保留仍在使用的素材与真机证据。

## 推送前核对

1. 查看 `git status --short` 和 `git diff --cached --stat`，逐项核对新文件。忽略规则不会自动取消已跟踪文件。
2. 执行[主机回归与构建](../CONTRIBUTING.md)、`git diff --cached --check`，核对提交树能独立生成资源并构建。旧分区与在线版应用不兼容。
3. 按用户授权推送到项目自己的 origin，核对远端分支提交。源码推送不包含二进制发布或设备写入。素材许可见 [NOTICE](../NOTICE.md)。
