# esp32-touch-asr

面向 **Waveshare ESP32-S3-Touch-AMOLED-2.06 N16R8** 的离线语音速记终端：按住说话，松手后在本机离线识别为中文文字。

![带壳界面设计预览](docs/preview.png)

> 图为按当前界面结构绘制的带壳设计预览（mockup），**不是实机照片，也不是固件截图**。外壳仅为概念设计，没有提供可打印 CAD/STL。**固件需按 [实机验收清单](docs/TEST_PLAN.md) 验证，不能用 CI 编译成功代替硬件测试。**

## 功能

| 模块 | 当前实现 |
|---|---|
| 录音 | 中央单个圆形按钮；长按约 500ms 触发短振并开始录音，按住持续录、松手停止；显示按最大时长递减的剩余倒计时；录音仅驻留 PSRAM，不写 SD 卡 |
| 语音识别 | LingASR Preview `0.2.0-preview.1` 离线识别；结果页自动执行并显示中文文本；可重新识别、回放刚才的录音、再次录音 |
| 识别分段 | 超过 8 秒的录音按低能量 20ms 帧边界切分（每段 ≤8s），逐段转写并拼接结果 |
| 结果页 | 回放刚录的音频（带进度条）、显示识别文本、spinner 进度、重新识别 / 再次录音 |
| 状态栏 | 统一显示时间（PCF85063 RTC，UTC+8）与仿电池图标电量（AXP2101），充电时显示充电状态图标 |
| 设置 | 日期/时间调整、音量、亮度 1–100% 无级、息屏超时 5–30s、振动开关、振动时长 10–500ms、屏幕唤醒方式（点击屏幕 / 向上滑动 / PWR 按键）；掉电保存（NVS） |
| 系统 | 息屏/触摸唤醒；音频与 ASR 各自独立任务，UI 保持响应 |

### 按键与唤醒

- **录音按钮**（屏幕中央）：长按约 500ms 触发短振并开始录音，按住持续录、松手停止；短按（<500ms）提示“长按按钮开始录音”。
- **BOOT 侧按钮**（右上角，GPIO0）：长按等价于录音按钮，按下瞬间立即触发电机振动，随后进入录音；释放停止。
- **PWR 侧按钮**（左下角，AXP2101 PKEY）：作为“电源键”唤醒方式时，息屏后按此键唤醒屏幕。
- **屏幕唤醒**（息屏后）：可选择“点击屏幕 / 向上滑动屏幕 / 点击 PWR 键”三种方式，掉电保存（NVS）。

### 硬件限制和明确未实现的内容

- **录音不写 SD 卡，也不内置 SD 卡文件系统。** 本项目精简了 `bsp_extra`，移除音频播放器 / 文件迭代器 / FATFS，仅保留录音与回放所需路径。
- 录音上限按可用 PSRAM 动态预估：`min(30s, floor((largest_free_block(SPIRAM) - 768KB) / 32000))`；实际可用上限以设备日志为准。
- 识别引擎在结果页首次识别时**懒创建**，单个进程仅一个引擎实例。LingASR 输入为 16kHz / 16-bit / 单声道 PCM16；SDK 未给出明确运行期内存表，PSRAM 余量与引擎分配失败路径需实机核对。
- 识别输出为中文 UTF-8 文本；不支持流式实时转写、说话人分离、时间戳。
- UI 使用 Noto Sans SC 的 LVGL 14 / 16 / 20 / 24px 字体子集，覆盖 GB2312 常用字、标点及应用内中文字符串；个别生僻字可能显示占位符。
- 不支持 OTA、后台预约录音、Wi-Fi / BLE（ESP32-S3 无经典蓝牙 A2DP）。
- BOOT 按键接在 strapping 引脚 GPIO0（内部上拉）；上电或复位瞬间按住可能进入下载模式，属硬件行为。

## 开发环境选择

- ESP-IDF **v5.5.6**（与 LingASR Preview SDK 文档一致）。
- LVGL **9.5.0**；`espressif/esp_codec_dev ~1.5`；`esp_lvgl_port ^2`。
- 本地保留官方修订版 BSP 和 `components/bsp_extra`，包含 ES8311 STD TX / ES7210 4-slot TDM RX 与共享音频会话。
- **16MB QIO Flash + 8MB OPI PSRAM**。不要把此分区表烧到 N32R8 / N8R8 设备。
- `dependencies.lock` 由首轮 CI 生成后提交；直接与传递依赖均锁定。

## 云端构建、下载、烧录

**不需要、也不要在本地编译。** 推送代码或在 GitHub **Actions → build → Run workflow** 触发；打 `v*` tag 则自动发布 [Release](https://github.com/icenfn/esp32-touch-asr/releases/latest)：

1. 在 GitHub Runner 用 `espressif/idf:v5.5.6` 容器执行 `idf.py set-target esp32s3` 和 `build`。
2. 用 `esptool merge_bin --fill-flash-size 16MB` 合并 bootloader + 分区表 + 应用 + 四个 ASR 资源分区为单个工厂镜像，并打包许可证与校验和。
3. 从 [Release](https://github.com/icenfn/esp32-touch-asr/releases/latest) 直接下载 `esp32-touch-asr-factory.bin`、`SHA256SUMS` 与 `esp32-touch-asr-licenses.zip` 许可证包；也可在成功的 Action 运行中下载 artifact，固件位于 `dist/`。
4. 按 [FLASHING.md](docs/FLASHING.md) 在本地**只烧录**；不调用任何本地构建命令。

## 代码结构

```text
main/
  main.cpp       启动：设置、板级、显示、音频、ASR、UI
  settings.*     NVS 偏好（appcfg）
  board.*        AXP2101 PMU / PCF85063 RTC / 振动马达 / BOOT+PWR 按键
  audio.*        单一音频工作任务：录音 / 回放 / 命令队列 / 状态快照
  asr.*          独立 core1 任务：LingASR 引擎、分段、逐段转写
  ui.*           LVGL 页面：录音 / 结果 / 设置，统一状态栏
  fonts/         Noto Sans SC 字体子集（lv_font_conv 生成）
  fonts.hpp      字体描述符与 Montserrat fallback
components/
  lingasr/                    LingASR Preview 组件（未修改）
  bsp_extra/                  精简的音频会话 + 编解码辅助
  waveshare__esp32_s3_touch_amoled_2_06/   官方 BSP 本地副本
assets/asr/                   ASR 模型 / 前端 / token / 解码 bin + 许可
tools/                        只读一致性校验、固件打包、预览图生成
.github/workflows/            云端固件构建与发布
```

音频工作任务独占录音 / 回放与编解码器状态；UI 通过有界队列发命令、通过互斥快照读取状态。ASR 在 core1 的独立任务运行，取消回调比较作业 id。所有 LVGL 调用在 BSP 显示锁或 LVGL 回调线程内执行。录音缓冲用 `std::shared_ptr` 持有，保证 ASR / 回放期间存活。

## 验证状态

以仓库 **Actions 的实际结果**为准；开发环境不运行编译。项目无连接的实物板卡，触摸方向、音频采样率切换、双麦声道映射、RTC/PMU 行为、LingASR 实际识别效果与断电恢复仍需 [TEST_PLAN.md](docs/TEST_PLAN.md) 实机验收。

## 参考与许可

- [微雪板卡资料](https://docs.waveshare.net/ESP32-S3-Touch-AMOLED-2.06/Resources-And-Documents/)
- [官方 factory](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-2.06/tree/main/examples/factory)
- [LingASR](https://github.com/LingCoreX-AI/LingASR)（Preview `0.2.0-preview.1`）

原创应用代码采用 MIT；Noto Sans SC 字体遵循 OFL 1.1；LingASR 核心资源遵循 LingASR Preview License 1.0（非开源，免费用途见许可）；上游组件及预编译库各自许可不变，见 [THIRD_PARTY.md](THIRD_PARTY.md)、[NOTICE](NOTICE) 和 [字体许可说明](THIRD_PARTY_FONTS.md)。
