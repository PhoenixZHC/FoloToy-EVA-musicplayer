# 2.0.0 网络电台

[按键操作与配网](USER_GUIDE.zh_CN.md) · [真机复测](EVA_BUFFER_RETEST.md) · [1.x 固定电台档案](history/EVA_RADIO.md)

设备没有出厂电台。首次选择「电台 → 搜索城市」，输入完整首字母后选「完成」。本机索引包含 392 个地名，匹配时忽略大小写。相同缩写会列出多个城市供选择。地名数不代表可播放电台数。

- `main/eva_cities.inc` 来自 [AreaCity](https://github.com/xiangyuecn/AreaCity-JsSpider-StatsGov) 的 `ok_data_level3.csv`。更新数据时在仓库根目录用 `python tools/online_radio_cities.py <CSV路径>` 重新生成并检查变更。保留 [MIT 许可](AreaCity-LICENSE.txt)。
- `main/eva_fm.c` 向 [Radio Browser](https://docs.radio-browser.info/) 查询名称包含城市中文名的电台。`main/eva_directory.c` 解析 M3U、校验条目及去重，每页最多 6 条。名称匹配可能漏台或误归属，目录不保证直播源长期可用。
- 选台后尝试直播流，播放器支持兼容的 MP3 音频。双击上键管理收藏，双击 OK 打开菜单。收藏上限 24，最近收听上限 12。联网且有记录时可尝试恢复最近电台。
- `main/eva_radio_player.c` 对部分蜻蜓线路尝试低码率及预连接。连接超时、缓冲耗尽仍会导致停顿。12 月 18 日的两项交接修复已通过主机故障注入，尚无相同弱网下的连续播放验收结论。

开发时运行 `bash tools/test_online.sh` 和 `python -m pytest -q tests/test_eva_radio_player.py tests/test_online_radio_probe.py`。需要实网抽样时先查看 `python tools/probe_online_radio.py --help`，区分目录命中、响应类型、音频解码和真实听感。
