# FoloToy AI Passport 在线版硬件开发指南

## 1. 适用范围

本文适用于 2.0.0。先核对 [BSP 引脚定义](../components/bsp/include/bsp_pins.h)、设备板型和分区，再按[开发检查](../CONTRIBUTING.md)验证。旧版 LVGL 界面、曲库、烧录及环境记录见 [1.x 原文](history/AI_HARDWARE_DEVELOPMENT_GUIDE.md)。

## 2. 硬件总览

当前代码针对 ESP32-C3 FoloToy AI Passport，使用 ESP-IDF 5.5.x（本次固件已在 5.5.4 构建）。MCU **没有 PSRAM**，外设 DMA 和 UI 都使用内部 RAM。

| 子系统 | 器件/方式 | 总线或资源 | 当前状态 |
| --- | --- | --- | --- |
| MCU | ESP32-C3 | 8 MB Flash | 已实现 |
| 显示 | ST7789P3，240 × 320，RGB565 | SPI2，40 MHz，mode 0 | 已实现 |
| 背光 | LCD LED 背光 | GPIO21，LEDC 5 kHz/10 bit | 已实现 |
| 按键 | UP/DOWN/OK 三键电阻分压 | GPIO0 / ADC1_CH0 | 已实现 |
| 音频 | ES8311，播放 + 麦克风录音 | I2C控制 + I2S0；电台仅TX，原接口全双工 | 已实现 |
| 电池 | CW2017 电量计 | 共享 I2C0，地址 0x63 | 已实现，可缺省 |
| 日志 | USB Serial/JTAG | 原生 USB GPIO18/19 | 已配置 |

仓库没有提供原理图、PCB、BOM、电池型号、充电芯片信息、LCD TE 引脚或板卡修订号。因此不能据此声称支持充电控制、USB 检测、休眠唤醒、屏幕读回、触摸或其他未在代码中出现的能力。

## 3. 完整引脚表

以下值来自 `bsp_pins.h`。变更硬件映射时只修改该文件，并同步更新本文和实机结果。

| GPIO | 功能 | 方向/外设 | 重要说明 |
| ---: | --- | --- | --- |
| 0 | 三键公共 ADC 节点 | ADC1_CH0 输入 | 外部 10 kΩ 上拉；也是启动相关管脚，硬件改动前需核对 ESP32-C3 strapping 要求 |
| 1 | LCD CS | SPI 输出 | ST7789P3 片选 |
| 2 | I2S DOUT | 输出 | MCU → ES8311，播放数据 |
| 3 | I2S WS | 输出 | MCU 为 I2S master |
| 4 | I2S DIN | 输入 | ES8311 → MCU，录音数据 |
| 5 | I2S BCLK | 输出 | 与收发共用 |
| 6 | I2S MCLK | 输出 | codec 配置要求使用 MCLK |
| 7 | I2C SCL | 双向开漏 | ES8311 与 CW2017 共用 I2C0 |
| 8 | LCD SCLK | SPI 输出 | SPI2，40 MHz，mode 0 |
| 9 | LCD MOSI | SPI 输出 | 当前没有 MISO，不能读屏 |
| 10 | I2C SDA | 双向开漏 | 软件启用内部上拉；实际硬件仍应有合适外部上拉 |
| 18/19 | USB Serial/JTAG | USB | 控制台使用，避免改作普通 GPIO |
| 20 | LCD DC | 输出 | 命令/数据选择 |
| 21 | LCD 背光 PWM | LEDC 输出 | 与常见 UART0 默认 TX 冲突，所以控制台不可切回该默认 TX |

LCD RST 和功放 PA 使能均定义为 `-1`：LCD 复位脚未接 MCU，驱动使用软件复位；功放被视为常通。若硬件版本不同，应填入真实 GPIO，并核对有效电平。

当前所有已用 GPIO 为 0–10、18–21。不要仅因某个号码未出现在表中就认定它可用；必须先结合板卡原理图和 ESP32-C3 封装/Flash 连接确认。

## 4. 启动与任务

`main/main.c` 准备背光、I²C、屏幕、DMA 完成回调和 NERV 首帧，初始化 nvs 与 eva_data，读取电量、界面状态，启动服务和按键。若提示存储初始化失败，先核对在线分区表，不自动擦除。启动音使用 8 kHz 单声道，音量读自保存值。进入主页后，界面任务处理按键和绘制，网络服务、下载、解码分开调度。详见[架构](../ARCHITECTURE.md)。

## 5. 面板与 DMA

- ST7789P3，物理/逻辑分辨率均为 240 × 320，当前为竖屏。
- SPI2_HOST、MOSI-only、40 MHz、SPI mode 0、8 bit 命令/参数、RGB565。
- LCD 需要反色命令，`BSP_LCD_INVERT_COLOR=1`。若换屏出现负片，只能在实测后调整。
- RST 为 `-1`，`esp_lcd_panel_reset()` 走 SWRESET。
- 当前 gap 为 `(0, 0)`，镜像 X/Y 都关闭。
- 厂商 porch、power、gamma 初始化表在 `bsp_display.c`。它来自特定面板参考例程，**不是通用 ST7789 默认值**；换面板应取得对应供应商序列。

在线界面直接生成 RGB565 像素。两块 240 × 10 缓冲共 9,600 字节。先选变化区域，再用 CRC 跳过未变化分块。等待 DMA 时释放界面锁，超时后保留在途缓冲，迟到回调后重绘。LVGL 仍提供图像类型及二维码支持。不要在按键回调中绘制或等待传输。

## 6. ADC 三按键

三个物理按键共享 GPIO0：3.3 V 经外部 10 kΩ 上拉到 ADC 节点，按键按下后分别通过 0 Ω、1 kΩ、2.2 kΩ 接地。

| 状态 | 理论电压 | 当前识别窗口 |
| --- | ---: | ---: |
| UP | 约 0 mV | `[0, 150)` mV（边界语义最终以 button 组件实现为准） |
| DOWN | 约 300 mV | `[150, 447)` mV |
| OK | 约 595 mV | `[447, 1900)` mV |
| 松开 | 约 3300 mV | 不属于任何按键窗口 |

绝不能用约 45 kΩ 且离散性大的 ESP32-C3 内部上拉替代 10 kΩ 外部上拉，否则三个档位会挤在低电压区并受温漂影响。

实现上的关键限制：

- BSP 先创建唯一的 ADC1 oneshot unit，再把同一句柄交给三个 `iot_button` ADC 设备；`bsp_button_read_mv()` 也复用它。不要为电压显示另建 ADC1 unit。
- ADC 衰减为 `ADC_ATTEN_DB_12`，必须与依赖的 button 组件内部配置保持一致。升级组件后要重新核对。
- ADC 校准句柄创建失败不影响按键事件，但 `bsp_button_read_mv()` 返回 `-1`。
- 回调来自 button 组件的定时器任务，不能阻塞、录音、播放或直接做重 UI 操作。

- BSP 传递 PRESS、CLICK、DOUBLE、LONG、HOLD、RELEASE。按键含义见[使用指南](USER_GUIDE.zh_CN.md)。屏保醒来时要抑制同一次按键触发的动作。

重标阈值时，可借助旧 Button demo 或临时诊断程序记录稳定电压，采集多块板、不同电量和合理温度范围的数据，再把相邻分布之间留裕量设置为边界。不要只用理论分压值。

## 7. 共享 I2C

I2C0 使用 SDA GPIO10、SCL GPIO7。ES8311 地址为 7 bit `0x18`，CW2017 为 7 bit `0x63`。共享总线由 `bsp_i2c.c` 单独拥有，各设备驱动调用幂等的 `bsp_i2c_init()` 并复用句柄。

重要规则：

- 不要在同一个 I2C port 上为扫描或单个设备再创建临时 master bus。
- 已在 IDF 5.5.x 环境发现：重复建总线后走错误清理可能解绑正式 SDA/SCL，使两个芯片同时失联。扫描必须用现有总线上的 `i2c_master_probe()`。
- `bsp_i2c_scan()` 扫描 0x08–0x77，适合启动诊断；它返回 OK 只表示扫描完成，不表示一定找到设备。
- CW2017 设备速率明确为 100 kHz。ES8311 控制接口由 `esp_codec_dev` 管理。
- ES8311 创建控制接口时库 API 要求 8 bit 地址，因此传入 `0x18 << 1`；其他使用 7 bit 地址的 ESP-IDF API 不应照搬此移位。

故障定位顺序：确认 `bsp_i2c_init()` 日志 → 扫描是否看到 0x18/0x63 → 检查供电、地、SDA/SCL 和外部上拉 → 检查地址格式 → 检查是否错误创建了第二条同 port 总线。

## 8. ES8311 音频

播放使用 ES8311、I2S0 与共享 I²C。播放、切换采样率和退出时需确保音频硬件由单一播放任务持有。BSP 保留全双工演示接口。

音频约束：

- `bsp_audio_set_format(hz, bits, ch)` 是使用 PCM 前的必要步骤。
- `esp_codec_dev_open()` 对已打开设备会直接返回而不重新配置采样率。因此格式变化时必须 close 后再 open；现有 BSP 已处理，不能删掉。
- close/open 周围的 I2S enable 是为满足驱动内部 disable 状态机，避免 READY 状态报错。
- 不要在 open 后手写 ES8311 REG01–REG06 时钟分频；驱动已根据采样率和 256×fs MCLK 配置。
- `no_dac_ref=true` 对单声道麦克风录音是必要的；改为 false 会让读入通道成为 DAC reference，表现为录音恒零。
- 全双工模式麦克风增益为30 dB；输出音量为0–100%，0%显式静音。曲线0%/-50 dB、70%/-15 dB、100%/+6 dB，70%及以下保留旧档位。用户确认响度改善，尚未单独确认100%无失真。
- `bsp_audio_read/write` 是阻塞调用，不能放在按键回调或 LVGL 任务中。
- I2S DMA 当前为 6 个 descriptor、每个 240 frame。更改 DMA 或 LVGL buffer 前必须联合评估内部 RAM。

## 9. CW2017 电池计

CW2017 在共享 I2C 地址 0x63。初始化读取 VERSION 确认在线，将 CONFIG 写为 0x00 进入正常模式，等待 100 ms 后使用芯片自带 Li-Poly profile。仓库刻意不写自定义电池 profile，因为开源用户的电池可能不同。

- SOC：读 0x04–0x05，仅返回高字节整数百分比；大于 100 视为未就绪并返回 `-1`。
- 电压：读 0x02–0x03 的 14 bit 值，换算为 `raw × 312.5 µV`，API 返回 mV。
- 事务超时当前为 100 ms，设备时钟为 100 kHz。
- 芯片不应答时初始化返回 `ESP_ERR_NOT_FOUND`，播放器仍运行，电量红条不点亮。

## 10. 在线分区与验收

| 分区 | 偏移 | 长度 |
| --- | --- | --- |
| nvs | 0x9000 | 0x6000 |
| phy_init | 0xf000 | 0x1000 |
| factory | 0x10000 | 0x700000 |
| eva_data | 0x710000 | 0xf0000 |

- 按[交付记录](RELEASING.md)检查版本、镜像和目标板。完整写入会清空用户数据。授权更新应用前先比对设备身份与实读分区表。保留用户原始备份，禁止公开。
- 检查开机画面、实际出声、按键、配网保存、双平台登录及切歌、歌词与封面、收藏掉电恢复、弱网电台和屏保唤醒。记录最小堆、最大连续块、丢键及 DMA 超时。
- 真实设备证据见[开发版复测](EVA_BUFFER_RETEST.md)。对每个版本分别标记测试固件、普通固件、回读、运行和人工听感。
