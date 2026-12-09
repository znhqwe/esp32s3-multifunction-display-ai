# 基于 ESP32-S3 的多功能智能显示与语音交互系统

> 湛江科技学院 · 电子信息工程专业 · 第三组实训项目
> 成员：曾锘铧、陈严懿、陈佩怡

基于正点原子 **DNESP32S3** 开发板（ESP32-S3 + ST7789 320×240 LCD + XL9555 按键扩展 + 音频编解码），使用 **ESP-IDF v5.3.1** 开发，融合自研串口/按键交互功能与 **小智 AI（xiaozhi-esp32）** 语音聊天工程，实现“按键 + 串口指令”双通道控制的多功能智能显示系统。

---

## 一、功能特性

| 模块 | 说明 |
| --- | --- |
| 开机 / 锁屏 | 开机显示欢迎界面，随后进入锁屏；按 **BOOT** 进入账号密码解锁 |
| 账号密码解锁 | 账号 `teamwork03`，密码依次按 **KEY3 → KEY0 → KEY1**；错误提示后重置 |
| 中文界面 | 内置 **542 项**（ASCII + 常用汉字）16/32 号点阵字库（16 与 32 索引对齐，含 GBK 编码表），支持 **UTF-8 / GBK** 双编码串口输入，基于官方 `lcd_display_char`（DMA、前景/背景色）绘制 |
| 图片显示 | 3 张 320×240 RGB565 图片，支持放大 / 缩小 / 上一张 / 下一张，缩略浏览时显示“当前张数/总张数” |
| 颜色显示 | 红、绿、蓝、黑、黄、白等颜色整屏填充 |
| 文字显示 | 可配置文字内容、字号（16/32）、前景色、背景色、显示位置并实时重绘 |
| 串口控制 | 中英文双关键字指令解析，兼容 stc-isp 等串口助手发送的 GBK 中文 |
| 小智 AI 语音 | 接入 xiaozhi-esp32，支持语音对话；AI 模式退出返回主菜单的稳定性仍待优化（见第九节） |

---

## 二、硬件与接线

- 开发板：正点原子 **DNESP32S3**（ESP32-S3，8MB PSRAM，16MB Flash）
- 显示屏：ST7789，320×240 横屏，SPI2（SCLK=12 / MOSI=11 / MISO=13 / CS=2）
- 按键：BOOT = GPIO0；KEY0/KEY1/KEY2/KEY3 经 **XL9555** I²C 扩展
- 串口：UART0，GPIO43(TX) / GPIO44(RX)，波特率 **115200**
- 音频：板载麦克风 / 扬声器（小智 AI 语音通道）

---

## 三、按键操作

| 场景 | 按键 | 作用 |
| --- | --- | --- |
| 锁屏 | BOOT | 进入账号密码登录 |
| 登录 | KEY3 → KEY0 → KEY1 | 输入密码，正确进入主菜单 |
| 图片功能 | KEY0 | 缩小（画面变小，进入缩略浏览） |
| 图片功能 | KEY1 | 放大（画面变大） |
| 图片 / 颜色 / 文字 | KEY3 | 返回主菜单 |

> 注：进入小智 AI（ST_CHAT）后当前不扫描 KEY0–KEY3，BOOT 也被小智占用为语音 / 配网键，故 AI 模式下**暂无物理按键退出通道**，只能用串口指令，且退出恢复不稳定（详见第九节）。

---

## 四、串口指令（115200，以回车结尾）

> 串口助手请使用**文本模式**发送；中文指令在 Windows 下通常为 **GBK** 编码，程序已自动转换为 UTF-8 匹配。

### 全局指令（任意功能内可用）

| 指令 | 作用 |
| --- | --- |
| `菜单` / `menu` / `exit` | 返回主菜单 |
| `锁屏` / `lock` | 进入锁屏 |
| `9` | AI 聊天中退出返回主菜单（仅识别 ASCII；AI 模式下中文“菜单 / 退出”暂不匹配，见第九节） |

### 主菜单

| 指令 | 作用 |
| --- | --- |
| `1` / `图片` / `pic` | 进入图片显示 |
| `2` / `颜色` / `color` | 进入颜色显示 |
| `3` / `文字` / `text` | 进入文字显示 |
| `4` / `AI` / `ai` / `chat` | 进入小智 AI 语音聊天 |

### 图片功能

| 指令 | 作用 |
| --- | --- |
| `图片一` / `图片二` / `图片三`（`pic1/2/3`） | 直接显示指定图片 |
| `上一张` / `prev`、`下一张` / `next` | 切换图片（循环） |
| `放大` / `big`、`缩小` / `small` | 缩放 / 缩略浏览 |

### 颜色功能

发送颜色名即可整屏填充：`红色/red`、`绿色/green`、`蓝色/blue`、`黑色/black`、`黄色/yellow`、`白色/white`。

### 文字功能（可组合配置后发送 `文字` / `show` 重绘）

| 指令 | 作用 | 示例 |
| --- | --- | --- |
| `内容 <文本>` / `set <文本>` | 设置显示内容 | `内容 你好` |
| `大小 16` / `大小 32` / `size 16` | 设置字号 | `大小 32` |
| `颜色 <颜色名>` / `color <颜色名>` | 设置前景色 | `颜色 红色` |
| `背景 <颜色名>` / `bg <颜色名>` | 设置背景色 | `背景 黑色` |
| `位置 X Y` / `pos X Y` | 设置左上角坐标 | `位置 40 60` |
| `文字` / `show` | 按当前配置重绘 | `文字` |

---

## 五、目录结构

```
teamwork03/
├── CMakeLists.txt            # 顶层 CMake（project(main)）
├── partitions.csv            # 分区表（nvs + model + ota_0/ota_1 双 OTA）
├── sdkconfig                # 当前工程配置（含板型 CONFIG_BOARD_TYPE_ATK_DNESP32S3）
├── sdkconfig.defaults*       # 默认配置
├── dependencies.lock         # 托管组件依赖锁定
└── main/
    ├── CMakeLists.txt       # 组件源文件清单（自研 C + 小智 C++）
    ├── main.c               # 主状态机：开机/锁屏/菜单/图片/颜色/文字/AI 调度、串口解析
    ├── spilcd.c / .h        # LCD 驱动封装：中文显示(UTF-8/GBK)、缩放绘图、矩形
    ├── xl9555.c / .h        # XL9555 IO 扩展与按键扫描
    ├── myiic.c / .h         # 软件 I²C
    ├── FontDotMatrix32.c/.h  # 统一字库：542项 16/32 号点阵索引+点阵+GBK编码表
    ├── spilcdfont.h          # 正点原子 LCD 字库 / ASCII 点阵数据
    ├── pic_office.h / pic_rbc.h / pic_rc.h  # 三张 RGB565 图片数据
    ├── boards/atk-dnesp32s3/  # 小智 AI 板级适配（正点原子 DNESP32S3）
    ├── application.cc/.h     # 小智 AI 应用主逻辑
    ├── protocols/            # MQTT / WebSocket 通信协议
    ├── audio_codecs/         # 音频编解码驱动
    ├── display/、led/、iot/、audio_processing/  # 小智 AI 各功能模块
    └── assets/              # 提示音等嵌入资源
└── tools/                  # 实训使用的 Windows 调试工具（第三方二进制，见第七节）
    ├── stc-isp.exe         # STC-ISP v6.0.86（串口调试 / 烧录辅助）
    └── PortHelper.exe       # 单片机多功能调试助手 v1.9.1（图片取模 / 文字点阵 / 串口）
```

> `build/`、`build_pre_merge/`、`managed_components/` 为编译产物与第三方依赖，**不纳入版本库**；首次构建由 ESP-IDF 自动拉取依赖。

---

## 六、编译与烧录

前置：安装 [ESP-IDF v5.3.1](https://docs.espressif.com/projects/esp-idf/zh_CN/v5.3.1/esp32s3/get-started/) 并配置好工具链。

```bash
# 1. 设置目标芯片（首次）
idf.py set-target esp32s3

# 2. 编译
idf.py build

# 3. 烧录并打开串口监视器（把 COMx 换成实际端口，如 COM6）
idf.py -p COM6 flash monitor
```

也可使用 VSCode 的 ESP-IDF 插件完成编译、烧录与监视；或用 esptool 烧录 `build/` 下生成的 bootloader、分区表与应用固件。

> 说明：本工程目标芯片为 ESP32-S3，**固件烧录使用 ESP-IDF / `idf.py`（底层为 esptool）**；`tools/` 下的 STC-ISP 与单片机多功能调试助手主要用于**串口调试、图片取模与文字点阵生成**，并非 ESP32-S3 的烧录器。

---

## 七、调试工具（`tools/`，Windows）

实训过程中使用到的两款 Windows 调试工具，随仓库归档以便复现取模 / 串口调试流程。二者均为**第三方免费软件、未做数字签名**，版权归原作者所有，本仓库仅作学习归档，不修改其程序。

| 文件 | 工具 / 版本 | 实训中的用途 | SHA256（校验完整性） |
| --- | --- | --- | --- |
| `tools/stc-isp.exe` | STC-ISP v6.0.86（STC 官方） | 串口助手收发指令、串口调试辅助 | `fe56ae0437abfda7162f74bd417797c3f390bedc29cc35ea0112031b63c8a16f` |
| `tools/PortHelper.exe` | 单片机多功能调试助手 v1.9.1（作者：温工） | 图片取模生成 RGB565 / 点阵数据、文字点阵文件生成、串口调试 | `cc598dee6a2baffa5359fd588230cc5d631adf8d83d3900573c7d758e34d1b68` |

使用提示：

- 两款工具均为 32 位 Windows GUI 程序，双击即可运行（无需安装）；若 SmartScreen 提示“未知发布者”，确认来源后选择“仍要运行”。
- 用 `PortHelper.exe` 对图片取模、生成文字点阵后，将得到的数组 / 头文件放入 `main/`（如 `pic_*.h`、`FontDotMatrix32.c/.h`），再按第六节重新编译烧录。
- 串口参数统一为 **115200、8N1、无流控**；发送中文指令时选择 **GBK** 编码（程序内部会转换为 UTF-8 匹配）。
- 若担心二进制入库的体积 / 版权问题，可改为在 GitHub Release 附件中分发，或仅在本节保留官方下载链接而不提交 `.exe`。

---

## 八、说明

- 小智 AI 的 WiFi 配网与语音凭据通过设备配网 / NVS 保存，源码与 `sdkconfig` 中**不含个人 WiFi 密码或 API Token**。
- 中文显示依赖内置字库，字库未收录的汉字（如部分生僻字）不会显示，属字库覆盖范围限制。
- 本项目为课程实训作品，小智 AI 相关代码遵循其原开源协议（xiaozhi-esp32）。

---

## 九、已知问题与待优化

> 本节记录实训过程中发现、但当前版本**尚未修复**的遗留问题，便于后续迭代与复现。

### 9.1 小智 AI 启动后难以稳定返回自研系统（待优化，优先级高）

**现象（实测）**

从主菜单进入“`4` / `AI` / `ai` / `chat`”启动小智 AI 语音交互后，基本无法稳定退出并回到自研的图片 / 颜色 / 文字主菜单：多数情况下串口退出指令无响应，或退出后屏幕 / 按键异常，最终需要**重新烧录固件**才能恢复正常。

**当前退出链路（代码现状）**

- 进入：`main.c` 主菜单分支先 `lcd_release()` 释放自研 SPI2/LCD，再调用 `ai_chat_start()`（`application.cc`）创建默认事件循环、初始化 NVS 并启动小智 `Application`，随后由小智 LVGL 接管屏幕。
- 退出：`main.c` 在 `ST_CHAT` 状态仅匹配 ASCII 指令 `exit` / `menu` / `back` / `9`，命中后依次执行 `ai_chat_stop()` → `spi_init()` 重建 SPI2 → `spilcd_init()` 重建 ST7789 → 切回 `ST_MENU` 并 `show_menu()`。
- 已确认的限制：
  1. **AI 模式下中文指令不生效**：`ST_CHAT` 分支在 `gbk_to_utf8()` 转换之前就 `return`，因此中文“菜单 / 退出 / 返回”不会被匹配，只有英文关键字与数字 `9` 有效。
  2. **AI 模式无物理按键退出通道**：主循环按键扫描条件为 `g_state != ST_LOCK && g_state != ST_CHAT`，`ST_CHAT` 时跳过 KEY0–KEY3 扫描；BOOT(GPIO0) 的自研中断 `exit_handler()` 仅翻转 GPIO1 电平、并不退出 AI，且 BOOT 同时被小智板级注册为“配网 / 按住语音监听”键。
  3. **退出后外设恢复不完整**：小智板级 `Board::Stop()`（`boards/atk-dnesp32s3/atk_dnesp32s3.cc`）会 `delete display_ / panel_ / panel_io_ / xl9555_` 并 `spi_bus_free(SPI2_HOST)`；但 `main.c` 的退出分支只重建了 SPI2 与 ST7789，**没有重新初始化 XL9555 / 软件 I²C（myiic）**，返回菜单后按键扫描可能失效。
  4. **重建 SPI 使用 `ESP_ERROR_CHECK`**：`spi_init()` 中 `spi_bus_initialize(SPI2_HOST, ...)` 若因总线 / DMA 未完全释放而返回错误，会直接 abort 重启，而非容错重试。

**待排查的可能根因（需结合 `idf.py monitor` 串口日志与 panic backtrace 确认，暂不定论）**

- `Application::Stop()`（`application.cc`）只删除了 `main_loop_task_`，**未等待并回收 `background_task_`**（该后台任务仅在 OTA 升级流程中执行 `WaitForCompletion()` + `delete`），也未注销默认事件循环上的事件回调；残留后台 / 事件回调可能访问已 `reset()` 的 `protocol_`、已 `delete` 的 display / panel / xl9555，引发空指针 / 野指针、死锁或 panic。
- 小智 `main_loop`（优先级 2）、`background_task`、音频与网络任务和自研 `app_main` 主循环（负责 UART 解析与退出处理）共存，高负载时自研主循环可能得不到及时调度，表现为退出指令“发了没反应”。
- SPI2 / DMA / 面板 IO 的释放与重建时序若不严格配对，可能导致 `spi_bus_initialize` 失败或屏幕不亮（系统实际已回到菜单但黑屏，易被误判为“没返回”）。

**后续优化方向**

1. 补全 `Application::Stop()` 资源回收：先 `background_task_->WaitForCompletion()` 再 `delete` 并置空，停止音频 / 唤醒任务，注销事件处理器（或改用独立事件循环），并增加“停止中”状态标志，保证残留回调不再访问已释放对象。
2. 在 `main.c` 增加统一的 `ai_exit_to_menu()`，退出时完整恢复自研外设：`spi_init()` + `spilcd_init()` + `myiic_init()` + `xl9555_init()`（封装为 `original_hw_restore()`）；`spi_bus_initialize` 改为可容错（已初始化则跳过，或先 `spi_bus_free` 再初始化），避免一次失败即 abort。
3. 增加可靠的本地退出兜底：在 `ST_CHAT` 也扫描 KEY3（或 BOOT 长按 / 双击）触发退出，并让 BOOT 退出逻辑与小智的语音 / 配网占用互斥。
4. 放宽串口匹配：把 `ST_CHAT` 分支移到 `gbk_to_utf8()` 之后，使中文“菜单 / 退出 / 返回”同样可退出。
5. 增加退出超时与软恢复：`ai_chat_stop()` 增加超时保护，失败时记录日志并 `esp_restart()` 软重启回到菜单，避免整机卡死只能重新烧录；必要时提高 UART 接收 / 主循环任务优先级并开启 Task Watchdog 定位卡死点。
6. 修复后做可重入测试：反复“进入 AI → 退出 → 再进入”，验证屏幕、按键、串口、音频与 WiFi 均能正常恢复。

**当前版本临时规避**

进入 AI 后若无法返回，可在串口助手（文本模式、115200、回车结尾）发送英文 `exit` / `menu` / `back` 或数字 `9` 尝试退出；若仍无响应，当前只能重新烧录固件恢复（按 RST/EN 复位是否有效尚未在本次实测中确认）。

**状态**：待优化（未修复）。
