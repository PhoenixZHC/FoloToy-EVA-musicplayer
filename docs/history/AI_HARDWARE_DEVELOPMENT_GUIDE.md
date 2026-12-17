> **1.x archive** · [2.0.0 documentation](../README.md) · 仅供历史查阅。旧分区、烧录命令及配网方式不适用于在线版。

# FoloToy AI Passport AI 硬件开发指南

本文是面向 AI 编程助手和新开发者的板级上下文入口。目标不是替代数据手册，而是准确说明**当前仓库已经确认的硬件事实、软件架构、不可随意改变的约束、扩展方式和验收方法**。

> 信息优先级：实际原理图/PCB 与实机结果 > `components/bsp/include/bsp_pins.h` > BSP 实现与本文件 > README。若几处信息冲突，不要凭经验猜测；应先指出冲突并请求原理图、板卡版本或实测结果。

## 1. 开始任何任务前

AI 应先完成以下检查：

1. 阅读 `AGENTS.md`、`CONTEXT.md`（本机存在时）、相关 README 和将要修改的文件；涉及板级行为时再读本指南的对应章节。
2. 执行 `git status --short`，保留用户已有改动，不覆盖、不清理无关文件。
3. 判断修改属于哪一层：可复用硬件能力放入 `components/bsp`；播放器、电台、设置、配网/上传页面和旧硬件验证示例放入 `main`。
4. 以 `bsp_pins.h` 为当前板卡引脚和面板参数的单一事实来源，不在 `.c` 文件重复写 GPIO、I2C 地址或屏幕尺寸。
5. 不确定板卡版本、极性、芯片寄存器或接线时，明确标注“未知/待实测”，不要把常见开发板参数当成本板事实。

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

## 4. 软件架构与启动流程

```text
app_main
  ├─ 先关闭背光 → I2C 扫描 → LCD/LVGL → 按键/电池 → NVS
  ├─ 绘制 NERV 首帧 → 点亮背光并播放内嵌启动音
  ├─ NERV 画面保留期间挂载 FAT 音乐分区并校验曲库
  └─ 动态曲库播放器（空曲库也可进入）
       ├─ UP / DOWN / OK 三键控制、音量页、电量条
       ├─ 长按 OK 中文设置：模式、亮度、音量、熄屏、网络、版本、操作说明
       ├─ 长按 UP：本地/电台切换；长按 DOWN：热点；电台双击 OK：城市/选台
       ├─ 本地：从 Flash 分块读取 FAM1/IMA ADPCM 音乐
       └─ 电台：保存网络STA → HTTP MP3 → TX/DAC，恢复最近电台
```

显示是 UI 的硬依赖，显示或 LVGL 初始化失败时 `app_main` 直接返回。按键和音频是播放器的关键依赖；电池是软依赖，读取失败不应导致播放器退出。旧 `demo_*.c` 文件仍可作为 BSP 验证参考，但当前主程序不再显示 demo 菜单。

公开 BSP API 位于 `components/bsp/include/`：

- `bsp_i2c.h`：共享总线初始化、句柄和扫描。
- `bsp_display.h`：LCD、背光以及可选 LVGL 接入。
- `bsp_button.h`：三键事件与校准电压读取。
- `bsp_audio.h`：codec 初始化、格式、阻塞式 PCM 收发和音量。
- `bsp_battery.h`：SOC 与电压。
- `bsp_pins.h`：硬件常量，不承载业务逻辑。

驱动初始化大多设计为幂等。音频 BSP 提供 `bsp_audio_deinit()`，播放任务在暂停或进入热点时释放音频硬件，为 Wi-Fi 留出内部 RAM；其他驱动没有统一的反初始化流程。不要假设可以随意重建总线或显示驱动。

## 5. 显示与 LVGL

### 5.1 面板事实

- ST7789P3，物理/逻辑分辨率均为 240 × 320，当前为竖屏。
- SPI2_HOST、MOSI-only、40 MHz、SPI mode 0、8 bit 命令/参数、RGB565。
- LCD 需要反色命令，`BSP_LCD_INVERT_COLOR=1`。若换屏出现负片，只能在实测后调整。
- RST 为 `-1`，`esp_lcd_panel_reset()` 走 SWRESET。
- 当前 gap 为 `(0, 0)`，镜像 X/Y 都关闭。
- 厂商 porch、power、gamma 初始化表在 `bsp_display.c`。它来自特定面板参考例程，**不是通用 ST7789 默认值**；换面板应取得对应供应商序列。
- 不要手写 MADCTL(0x36) 与现有 mirror/rotation 配置竞争。LVGL 注册显示时还会重新设置旋转。

### 5.2 LVGL 内存和线程规则

ESP32-C3 无 PSRAM。当前 LVGL 显示缓冲为 `240 × 20` 像素的单 DMA 缓冲，RGB565 约 9.6 KB；`sdkconfig.defaults` 的 LVGL 内部池为48 KiB（49152字节）。不要直接改为大行数双缓冲，也不要扩大 UI 内存池而不检查内部 RAM、最大连续堆和 I2S DMA 初始化。

LVGL 非线程安全：

- LVGL 定时器回调运行在 LVGL 上下文，可直接操作对象。
- 按键回调运行在 button 组件任务中，必须 `bsp_lvgl_lock()` / `bsp_lvgl_unlock()`。
- 音频任务等其他 FreeRTOS 任务同样必须加锁。
- 获取锁失败时应安全退出，且每条成功加锁路径都必须解锁。
- 页面退出时先停止可能访问页面对象的定时器/任务，再删除 screen，并将静态对象指针置空。

`swap_bytes=true` 是必要配置：LVGL 产生小端 RGB565，而 LCD 的 SPI 数据需要高字节在前。颜色异常时应先核对该标志、RGB/BGR 顺序、反色和面板序列，不要一次修改多个变量。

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
- 事件包括 PRESS、CLICK、DOUBLE、LONG。当前播放器短按切歌/换台与播放，长按 UP 切换本地/电台、主页面长按 DOWN 打开热点、长按 OK 打开中文设置；电台双击 OK 进入城市/电台列表，列表内长按 DOWN 返回；音量在设置内调整。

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

MCU 是 I2S master，ES8311 是 slave；I2S0 的 TX/RX 全双工通道共享 MCLK/BCLK/WS。当前数据通路为标准 I2S、16 bit slot 设置、双 slot 物理总线，但对外演示以 16 kHz/16 bit/单声道 PCM 打开 codec。

| 信号 | GPIO | 数据方向 |
| --- | ---: | --- |
| MCLK | 6 | MCU → codec |
| BCLK | 5 | MCU → codec |
| WS | 3 | MCU → codec |
| DOUT | 2 | MCU → codec/扬声器播放 |
| DIN | 4 | codec/麦克风 → MCU |

音频约束：

- `bsp_audio_set_format(hz, bits, ch)` 是使用 PCM 前的必要步骤。
- `esp_codec_dev_open()` 对已打开设备会直接返回而不重新配置采样率。因此格式变化时必须 close 后再 open；现有 BSP 已处理，不能删掉。
- close/open 周围的 I2S enable 是为满足驱动内部 disable 状态机，避免 READY 状态报错。
- 不要在 open 后手写 ES8311 REG01–REG06 时钟分频；驱动已根据采样率和 256×fs MCLK 配置。
- `no_dac_ref=true` 对单声道麦克风录音是必要的；改为 false 会让读入通道成为 DAC reference，表现为录音恒零。
- 全双工模式麦克风增益为30 dB；输出音量为0–100%，0%显式静音。曲线0%/-50 dB、70%/-15 dB、100%/+6 dB，70%及以下保留旧档位。用户确认响度改善，尚未单独确认100%无失真。
- `bsp_audio_read/write` 是阻塞调用，不能放在按键回调或 LVGL 任务中。
- I2S DMA 当前为 6 个 descriptor、每个 240 frame。更改 DMA 或 LVGL buffer 前必须联合评估内部 RAM。

电台通过bsp_audio_init_playback()仅创建TX/DAC；不创建RX DMA，也不配置麦克风增益。其4 KiB输入、4608字节PCM和6144字节任务栈需与Wi-Fi共同核算。原bsp_audio_init()保留全双工，运行中不可直接混用两种初始化模式。

旧 Audio demo 使用独立 4 KB 栈任务：OK 播放 1 秒 1 kHz 方波，UP 录 3 秒再回放。该文件现在主要作为 BSP 音频参考。当前本地播放器仅将 8 kHz 单声道 EVA1/IMA ADPCM 启动音内嵌在应用镜像；用户歌曲经浏览器转为 8 或 12 kHz FAM1/IMA ADPCM，存入 FAT 音乐分区，由播放任务分块解码，不做录音。

录音缓冲约 96 KB，是旧 demo 中最显著的瞬时堆分配，可能因碎片或其他功能增大而失败。新增长录音应优先采用分块流式处理或外部存储，不可假设存在 PSRAM。

当前 demo 的退出会直接删除音频任务。如果任务正阻塞于 codec 读写，实际硬件上需特别验证退出行为；若扩展为生产逻辑，应设计可取消的分块循环与明确的任务退出握手。

## 9. CW2017 电池计

CW2017 在共享 I2C 地址 0x63。初始化读取 VERSION 确认在线，将 CONFIG 写为 0x00 进入正常模式，等待 100 ms 后使用芯片自带 Li-Poly profile。仓库刻意不写自定义电池 profile，因为开源用户的电池可能不同。

- SOC：读 0x04–0x05，仅返回高字节整数百分比；大于 100 视为未就绪并返回 `-1`。
- 电压：读 0x02–0x03 的 14 bit 值，换算为 `raw × 312.5 µV`，API 返回 mV。
- 事务超时当前为 100 ms，设备时钟为 100 kHz。
- 芯片不应答时初始化返回 `ESP_ERR_NOT_FOUND`，播放器仍运行，电量红条不点亮。

播放器每约 30 秒读取一次 SOC；1–33% 显示一条、34–66% 两条、67–100% 三条，0% 或无效读数不亮。这是读数分段显示，不代表电池已完成标定。

SOC 准确度取决于电芯与 profile 的匹配程度。本驱动给出的是电量计读数，不等于实验室标定结果。若产品需要准确 SOC，必须取得电芯参数、CW2017 数据手册和供应商 profile，并完成完整充放电验证。

## 10. Flash、控制台和资源预算

FoloToy AI Passport 的所有硬件批次均使用 8 MB Flash，`sdkconfig.defaults` 因此固定使用 8 MB Flash 镜像配置；烧录时仍允许按实际探测容量更新镜像头。若实机探测结果不是 8 MB，应视为硬件、料号或连接异常并先确认，不能为了让未知板卡启动而把项目默认值降为 4 MB。

控制台固定为 USB Serial/JTAG，不使用 UART0 默认输出，因为其 TX GPIO21 与背光冲突。任何日志接口修改都必须同时检查引脚占用。

内存审查至少关注：

- LVGL静态内存池48 KiB；电台输入4096字节、PCM4608字节、任务栈6144字节；
- LCD DMA buffer 约 9.6 KB；
- I2S DMA descriptor/frame buffer；
- Audio demo 96 KB 录音堆；
- Wi-Fi AP/HTTP 服务与 FAT 曲库扫描的运行时占用；
- 各 FreeRTOS 任务栈和最大连续空闲块。

新增图片、字体、网络栈、TLS、音频缓存或双缓冲时，应记录 build 后的静态 RAM/Flash 使用，并在运行时记录 free heap 与 largest free block。总 free heap 足够不代表能成功分配大连续缓冲。

## 11. 新功能的正确落点

新增可复用硬件驱动：

1. 在 `components/bsp/include/` 添加 `bsp_<feature>.h`，API 使用 `bsp_` 前缀。
2. 在 `components/bsp/src/` 实现，硬件常量放 `bsp_pins.h`。
3. 更新 `components/bsp/CMakeLists.txt` 的 SRCS/REQUIRES；新第三方组件加入 `idf_component.yml`。
4. 初始化应尽量幂等，错误应返回 `esp_err_t` 并输出包含引脚/地址的诊断日志。
5. 明确 API 的线程、阻塞、内存所有权、任务上下文和失败返回值。

新增播放器功能应放在 `main/eva_player.c` 的页面和按键流程、对应的模型或独立服务模块中。耗时操作放工作任务，跨任务访问 LVGL 时加锁；页面退出时先停止访问该页面的任务或定时器，再删除对象。旧 `demo_*.c` 仅作为板级验证参考，当前 `app_main` 没有 demo 菜单或 `DEMOS[]` 注册流程。

## 12. 开发环境搭建

项目要求 ESP-IDF 5.5.x，推荐与已知开发环境一致使用 **ESP-IDF 5.5.4**。不要直接使用系统中的任意 `idf.py`，也不要将 Arduino、PlatformIO 或其他 ESP-IDF 版本生成的配置混入当前工程。

### 12.1 Linux / WSL 准备

以 Ubuntu/Debian 为例，先安装 ESP-IDF 常用依赖：

```bash
sudo apt update
sudo apt install -y git wget flex bison gperf python3 python3-pip \
    python3-venv cmake ninja-build ccache libffi-dev libssl-dev \
    dfu-util libusb-1.0-0
```

WSL 可以用于编译，但烧录和串口监视需要将 USB 设备转发给 WSL；若没有可靠的 USB 转发，可在 WSL 编译、在原生 Linux 或 Windows ESP-IDF 环境烧录。

### 12.2 安装 ESP-IDF 5.5.4

建议把 ESP-IDF 放在仓库之外，避免工具链文件被误提交。以下路径只是示例，可按本机目录调整：

```bash
mkdir -p "$HOME/esp"
cd "$HOME/esp"
git clone --recursive --branch v5.5.4 \
    https://github.com/espressif/esp-idf.git esp-idf-v5.5.4
cd esp-idf-v5.5.4
./install.sh esp32c3
```

如果 clone 时没有完整取得子模块，可在 IDF 目录补执行：

```bash
git submodule update --init --recursive
```

每个新终端都需要激活该环境：

```bash
source "$HOME/esp/esp-idf-v5.5.4/export.sh"
idf.py --version
```

版本输出应为 ESP-IDF v5.5.4。仓库维护者若已提供 `get_idf554` shell 快捷命令，也可以用它代替 `source .../export.sh`，但该命令不是仓库文件的一部分，不能假设所有机器都存在。

可选地在自己的 shell 配置中定义快捷函数：

```bash
get_idf554() {
    source "$HOME/esp/esp-idf-v5.5.4/export.sh"
}
```

修改 `~/.bashrc` 或 `~/.zshrc` 属于用户级环境变更，AI 执行前应获得用户授权；仅在文档中给出示例不代表可以自动修改。

### 12.3 获取工程依赖并首次构建

进入项目根目录后执行：

```bash
get_idf554                    # 或 source 对应 export.sh
idf.py set-target esp32c3
idf.py reconfigure
idf.py build
```

首次配置/构建时，ESP-IDF Component Manager 会根据 `components/bsp/idf_component.yml` 获取 LVGL、`esp_lvgl_port`、`button` 和 `esp_codec_dev` 等依赖，并生成 `managed_components/`、`dependencies.lock`、`sdkconfig` 和 `build/` 等状态。不要手工修改 `managed_components` 中的依赖源码；需要改变依赖版本时修改 manifest/lock，并重新构建验证。

`idf.py set-target esp32c3` 会重建目标相关配置。新 checkout、曾为其他芯片配置过的目录或目标变化时必须执行；普通增量构建不必每次执行。

检查生效的关键配置：

```bash
grep -E 'IDF_TARGET|ESP_CONSOLE_USB_SERIAL_JTAG|SPIRAM|FLASHSIZE' sdkconfig
```

预期目标为 ESP32-C3、控制台为 USB Serial/JTAG、Flash 为 8 MB，并且不启用 PSRAM。`sdkconfig.defaults` 只影响新生成配置；已有 `sdkconfig` 不会自动完全跟随 defaults。defaults 变化后应检查配置差异，必要时备份有用选项后执行 `idf.py fullclean` 并重新配置。

### 12.4 连接、烧录与监视

使用支持数据传输的 USB 线连接板卡，先识别串口：

```bash
ls /dev/ttyACM* /dev/ttyUSB* 2>/dev/null
idf.py -p /dev/ttyACM0 flash monitor
```

本板默认使用 ESP32-C3 原生 USB Serial/JTAG，Linux 上通常表现为 `/dev/ttyACM0`，但实际编号可能变化。不要把示例端口硬编码到工程。

退出 monitor 使用 `Ctrl+]`。只监视而不烧录可执行：

```bash
idf.py -p /dev/ttyACM0 monitor
```

若当前用户没有串口权限，在 Ubuntu/Debian 通常可加入 `dialout` 组：

```bash
sudo usermod -aG dialout "$USER"
```

该权限在注销并重新登录后生效。不要用长期 `sudo idf.py` 规避权限问题，否则生成文件可能归 root 所有，后续普通构建会失败。

如果设备不出现，依次检查 USB 线是否支持数据、USB 端口、`dmesg`/设备管理器、板卡供电和下载模式。不要先改 GPIO18/19 或把控制台切到 UART0；UART0 默认 TX GPIO21 会与 LCD 背光冲突。

### 12.5 环境自检与常见问题

```bash
which idf.py
idf.py --version
echo "$IDF_PATH"
python --version
git status --short
idf.py build
```

| 症状 | 处理方式 |
| --- | --- |
| `idf.py: command not found` | 当前终端未 source ESP-IDF 的 `export.sh` |
| IDF 版本不是 5.5.x | 激活 5.5.4 环境；不要继续用错误版本生成配置 |
| Python 包或工具链缺失 | 在对应 IDF 目录重新执行 `./install.sh esp32c3` |
| 组件下载失败 | 检查网络、代理和证书；不要伪造 `managed_components` 内容 |
| 配置与源码不一致 | 先 `idf.py reconfigure`；仍异常时再考虑 `idf.py fullclean` |
| 串口 permission denied | 加入 `dialout` 并重新登录，确认设备节点所属组 |
| 能烧录但无日志 | 确认 USB Serial/JTAG 配置和正确端口，不要默认改用 GPIO21 UART TX |
| 构建目录来自其他 IDF | 激活 5.5.4 后 `idf.py fullclean`，再 set-target/build |

环境验收标准是：`idf.py --version` 正确、`idf.py build` 无错误、设备可烧录、monitor 能看到播放器启动日志，并且启动后没有持续重启或 assert。

## 13. 构建与验证

推荐环境：

```bash
get_idf554
idf.py set-target esp32c3   # 新 checkout 或目标变化时
idf.py build
idf.py flash monitor
```

配置陈旧时可执行 `idf.py fullclean`，但这会删除生成的 build 状态；不要用它处理源码工作区问题。

仓库有播放器状态、FAM1 格式、浏览器编码器、时钟、歌名布局、像素计算、素材生成，以及曲库故障恢复、HTTP 版本校验、网页请求和预置镜像打包的主机测试。`idf.py build` 仍是最低固件构建检查，硬件变更必须上板。`1.2.1` 的字体与衍生资源、启动音、预置歌曲和完整镜像均在本地生成，不纳入 Git，步骤见 `docs/ASSET_PREPARATION.md`。

2026-10-01 修复版完整镜像已写入 COM14：ESP32-C3 revision v1.1、8 MB Flash，8,388,608 字节从 `0x0` 写入，数据哈希校验通过并发出硬件复位。构建应用为 `0x19a2d0`，应用分区剩余 417,072 字节；静态 DIRAM 使用 256,094 / 321,296 字节，运行时堆尚未测量。本轮未采集新启动日志，也未确认实际播放与显示；9 月启动日志正常等历史结果不能作为本版验收。

### 2026-10-30 历史电台版

当日应用0x1ed3c0（2020288字节），2 MiB分区余76864字节，静态DRAM余112364字节；LVGL池48 KiB，TCP接收窗口11520字节、邮箱10、SACK开启。已仅更新应用并通过校验，保留音乐和NVS。用户确认最终EVA布局、约一分钟连续听音、本地/电台设置入口和音量改善；长期、跨网络、全部89台试听及100%无失真等仍待验收。原始日志与备份不公开，摘要见[实机记录](../HARDWARE_TEST_20261030.md)。

Linux本机已安装的隔离环境可用.venv/bin/python tools/idf_linux.py build size；包装器不安装工具，其他机器按本指南准备ESP-IDF和素材。

### 2026-11-01 历史版本

应用 0x1e8470（1999984 字节），2 MiB 分区余 97168 字节，静态 DRAM 余 112356 字节；运行时 LVGL 峰值 24000 字节。仅应用烧录及哈希校验通过，串口确认模式往返、热点扫描/上传/退出、设置保存与本地/电台输出；新版布局和实际听感仍待用户确认。主机 Python 32 通过/1 跳过，独立 C 9 程序和 JS 3 脚本通过。完整 8 MiB 空曲库镜像仅做本地合并与校验，未再次整片刷机，使用边界见[发布说明](../RELEASING.md)。

### 通用上板验收

- USB Serial/JTAG 有稳定启动日志，无重启循环、assert、watchdog 和持续错误。
- I2C 扫描看到预期的 0x18；装有 CW2017 的板还应看到 0x63。
- 开机无持续白屏，NERV 首帧与启动音及时出现；曲库扫描结束后进入播放器，默认停止播放。
- `OK` 可播放/暂停，`UP`/`DOWN` 可上一首/下一首。
- 长按 `UP` 切换本地/电台；长按 `OK` 打开设置，选中音量后用上下键以 5% 调节，保存后重启检查持久化。
- 任一主页面长按 `DOWN` 停止当前音源并进入热点页，连接无密码的 `EVA-PLAYER-XXXX`，在 `http://192.168.4.1/` 上传音乐；退出、重进热点后页面仍可访问。
- 上传后的歌曲可播放、中文歌名正常显示，重启后曲库保留；在网页删除歌曲后设备曲库也相应更新。
- 电量条按 CW2017 SOC 分段显示；电量计不可用时不亮且播放器继续运行。
- 一首歌播完后停留约 2 秒，再自动播放下一首。
- 曲末等待期间进入设置调音量仍自动下一首；短按切歌取消等待，长按 UP 切换音源。
- 预置歌曲与上传歌曲均可删除、释放空间，重启不恢复；全部删除后显示空曲库。
- 两个管理页面交替增删歌曲，旧页面删除／同步歌名收到冲突后刷新，不误操作新列表；退出再进入热点后旧会话也应被拒绝。
- 删除后剩余歌曲可加载，上传可复用空槽并同步正确歌名；物理断电测试需另行授权并使用可丢弃曲库，主机故障注入不等于任意 FAT 损坏可恢复。
- 反复播放、暂停和切歌后无堆持续下降、对象悬挂或任务泄漏。

新增电台/设置验收：长按UP切换本地/电台，两种模式均可长按OK打开设置；主页面长按DOWN进入热点，电台双击OK选城市/电台，列表内长按DOWN返回；扫描配网、帮助、亮度、音量、版本、熄屏和首键唤醒分别检查。本轮串口证据及未确认项目见[11月1日实机记录](../HARDWARE_TEST_20261101.md)。

### 按修改类型追加验收

| 修改类型 | 必须观察的实机结果 |
| --- | --- |
| 引脚/I2C | 扫描、所有共享设备、启动冲突、USB 日志 |
| LCD 序列/旋转/颜色 | 红绿蓝白黑色块、方向、边缘裁切、负片、字节序、背光 100/50/10% |
| ADC/按键 | 松开和三键实测 mV、单击/双击/长按、不同电量下的裕量 |
| codec/I2S | 启动音和 8/12 kHz 曲目播放速度、音量变化、暂停时资源释放、格式切换；录音改动另测旧 demo |
| 电池 | 合理 SOC 和 mV、无电量计时正确降级、断续 I2C 的错误恢复表现 |
| DMA/内存/UI | build 内存报告、运行时最小堆/最大块、音频与刷屏并发稳定性 |
| 分区/热点/上传 | 备份旧数据、同时刷分区表和应用；上传、删除、重启保留、重复进出热点 |

## 14. 故障症状速查

| 症状 | 优先检查 |
| --- | --- |
| 无画面但背光亮 | LCD CS/DC/MOSI/SCLK、厂商序列、SWRESET、DISPON、SPI mode |
| 上电后白屏或 NERV 出现过晚 | 背光是否在首帧绘制前打开、是否把曲库扫描放在 NERV 显示之前 |
| 颜色颠倒或怪色 | `swap_bytes`、RGB/BGR、反色配置；一次只改一个变量 |
| 画面旋转修改无效 | `bsp_display_lvgl.c` rotation 覆盖底层 mirror |
| 背光或串口异常 | GPIO21 与 UART0 默认 TX 冲突 |
| 三键混淆/误触 | 外部 10 kΩ 上拉、实测电压、阈值、ADC attenuation 一致性 |
| `adc1 is already in use` | 是否又创建了 ADC1 oneshot unit |
| 两个 I2C 芯片同时失联 | 是否在 I2C0 上创建了第二条临时总线 |
| 只找不到 ES8311 | 地址 API 是否要求 `0x18 << 1`、codec 供电 |
| 音频快/慢或变调 | 格式变化是否执行 close/open、采样率/MCLK，勿手改时钟寄存器 |
| 录音全零 | `no_dac_ref` 是否为 true、DIN GPIO4、麦克风通路和输入增益 |
| 录音缓冲分配失败 | C3 无 PSRAM；缩短录音或改流式，检查 largest free block |
| 电量显示 `--` | 0x63 是否应答、SOC 是否读到 >100/0xFF、profile/启动等待 |
| 加大 UI 后 I2S NO_MEM | LCD 双缓冲/LVGL pool 与 I2S DMA 争夺内部 RAM |
| 播放后热点页面无法打开 | 播放任务是否释放 codec/I2S 与任务栈、AP/HTTP 启动日志、客户端地址 |
| 上传失败或曲库丢失 | 浏览器编码输出长度、分块 offset、FAM1 校验、FAT 空间和分区表 |

## 15. AI 提交前自检

- [ ] 变更没有硬编码重复的引脚、地址、尺寸或板级参数。
- [ ] 没有把未经源码、原理图或实测证实的能力写成事实。
- [ ] 没有创建第二个 I2C0 bus 或第二个 ADC1 unit。
- [ ] 非 LVGL 上下文访问 `lv_*` 时持有锁。
- [ ] 阻塞式硬件操作不在按键回调/LVGL 任务中。
- [ ] 页面退出顺序能阻止后台任务访问已删除对象。
- [ ] 音频格式变化仍执行 close/open，ES8311 时钟寄存器和 `no_dac_ref` 未被误改。
- [ ] 内存增加已同时考虑 LVGL、LCD DMA、I2S DMA、任务栈和最大连续堆。
- [ ] `idf.py build` 通过并检查了 warnings；不能构建时说明真实原因。
- [ ] 上传协议、编码器或目录变更运行对应的 JS/C 主机测试，并在实机验证上传与重启持久性。
- [ ] 发布前确认 Git 索引不含本地字体及其生成字形、`web_ui.h`、启动音、用户歌曲或完整固件。
- [ ] 需要实机验证的项目明确列出，未把“编译通过”写成“硬件验证通过”。
- [ ] `git diff` 只包含任务范围内的改动，用户原有修改保持不动。

## 16. 仍需硬件资料确认的事项

要把本指南提升为可用于量产的完整硬件规范，还需补充：板卡修订号和原理图、PCB/BOM、LCD 模组完整料号及初始化来源、电池型号与容量、CW2017 profile、充电/电源路径、扬声器和麦克风参数、功放型号及使能极性、I2C 外部上拉值、各电源域与最大电流、未用 GPIO 的实际连接，以及温度/电压/EMC 验证结果。

在这些资料缺失时，AI 可以安全开发现有 BSP 覆盖的功能，但对新增低功耗、电源控制、充电、未用引脚复用、音频功率或电池精度需求，必须先请求硬件证据。

## 2026-11-03 正式版 1.2.1

Ubuntu 开发电脑使用 .venv/bin/python tools/idf_linux.py build size，默认 build_linux_repo/ 内独立 sdkconfig，显式采用仓库 sdkconfig.defaults 和 ESP32-C3。每次构建校验全部默认项及网页生成摘要，不能复用根目录历史 sdkconfig 或旧输出。

ESP-IDF 5.5.4 构建通过；应用 1,999,696 字节，应用分区余 97,456 字节，静态 DRAM 余 112,422 字节，主机 47 项通过、0 失败。NERV 屏保独立亮度、网页配网修复和电台缓冲恢复已纳入。用户确认屏保 Logo、变暗、首键正常及电台基本无卡顿，取消 30 分钟长测；这些设备观察来自正式版本升级前相同播放修复代码的 1.2.0-dev。正式 1.2.1 只构建打包，未重刷。

当时完整 BIN 为 release/FoloToy-EVA-1.2.1-full-8MB-20261103.bin，8 MiB / 0x0，空 NVS、PHY 和曲库；刷入覆盖歌曲及设置。分段、版本、空白区和 SHA256 校验通过。完整验收边界见[11月3日记录](../HARDWARE_TEST_20261103.md)和[发布说明](../RELEASING.md)，历史记录不能代替当前实机验收。

## 2026-11-10 正式版 1.2.2

新增南通交通 FM92.9、音乐 FM91.8，共20城91台；原有台ID、分区及操作不变。两路主机 MP3 取样通过。ESP-IDF5.5.4构建通过，应用2,000,144字节、程序分区余97,008字节、静态DRAM余112,422字节；13项 Python 和1个 C 目录程序通过。完整包 release/FoloToy-EVA-1.2.2-full-8MB-20261110.bin（8 MiB、偏移0x0）及分段/版本/空白区校验通过，刷入会覆盖歌曲和设置。本轮未刷机、未实机试听；旧版实机记录不覆盖新增电台。详见[发布说明](../RELEASING.md)。
