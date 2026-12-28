# esp32-touch-asr

适用于 **Waveshare ESP32-S3-Touch-AMOLED-2.06 N16R8**（16 MB Flash / 8 MB PSRAM）的离线语音速记固件。

- **录音**：长按屏幕按钮或 BOOT 约 0.5 秒，松手自动识别。可回放、重新识别或保存文字到备忘录。录音仅驻留内存。
- **备忘录**：新建、编辑、删除、全文搜索（英文忽略大小写）。本机最多 128 条，每条 2000 字节。点输入框切换 26 键、9 键、数字和符号；中文用全拼或九键拼音选词，英文九键点选字母。
- **设置**：时间、音量、亮度、振动、息屏和唤醒方式（点击、上滑、PWR）。

## 烧录

从 [Release](https://github.com/icenfn/esp32-touch-asr/releases/latest) 下载 `esp32-touch-asr-factory.bin`，核对发布页 SHA-256。**整片烧录会覆盖设置和备忘录，请先备份。** 按住 BOOT 接入 USB 后松开，将 `PORT` 替换为实际串口，写入地址 `0x0`：

```sh
python -m esptool --chip esp32s3 --port PORT --baud 460800 write_flash 0x0 esp32-touch-asr-factory.bin
```

仅通过 [GitHub Actions](https://github.com/icenfn/esp32-touch-asr/actions) 构建（ESP-IDF 5.5.6）。本地只运行 `python3 tools/check_project.py`。触摸、录音、断电保存、刷新速度和功耗需实机验收。

## 项目约定

发布验收以 GitHub Actions 的构建校验和 Release 元数据为准，不重复下载发布镜像。

应用代码 [MIT](LICENSE)。LingASR Preview 0.2.0-preview.1 核心资源非开源，免费使用范围及商业授权见[许可](assets/asr/LICENSE.md)。[第三方声明](THIRD_PARTY.md)和许可证随镜像内置于 `notices` 分区（`0xF84000` 起的 ZIP）。
