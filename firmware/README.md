# Echo × NOTE4 独立固件

适用于 **ZECTRIX NOTE4 黑白屏，ESP32-S3 N16R8，16 MB Flash，8 MB PSRAM，400 × 300**。不支持 NOTE4C 四色屏。此为社区固件，设备直连 WithEcho，日常使用无需电脑或 NAS 常开。

[下载固件和校验文件](https://github.com/yingling686/echo-note4/releases/tag/firmware-2026.12.23) · [安装与回退](#安装与回退) · [从源码构建](#从源码构建)

**想保留原厂系统和局域网推送功能，请用 [Windows 或 NAS 版](../README.md)。** 首装镜像会覆盖整片 Flash，包括原厂系统、配网、授权和本地记录。刷写前务必备份并确认能恢复。未确认型号、分区或设备启用了安全启动或 Flash 加密时，请勿套用下方命令。

## 画面与操作

下图由公开版渲染代码在电脑上生成，待办、日常及课表为示例。漫画沿用仓库已发布的日记样图展示分屏方式。墨水屏实际灰度会受屏幕和环境影响。

| 时钟 | 待办清单 |
| --- | --- |
| ![时钟](screens/clock.png) | ![待办清单](screens/todo.png) |
| **日常** | **日记漫画** |
| ![单页日常](screens/daily.png) | ![漫画分屏示例](../docs/screens/diary.png) |
| **月课表** | **奇门排盘** |
| ![月课表](screens/month.png) | ![时家转盘](screens/qimen.png) |

- 每页约两分钟，短按确认切换栏目，上下键翻页。待办只读，完成或删除请在 Echo App 操作。
- 日常每条一页，正文最多七行，标签单独显示。漫画读取最新日记的首张可用图片，按屏宽分屏，使用 16 灰阶显示。
- 月课表按北京时间工作日八节课判定。问号表示待核，上下键选择，确认两次打卡，长按确认约 1.5 秒退出选择。跨节可独立确认。手动确认记录仅保存在本机。课表时间和教学关键词在 [echo_data.cc](main/echo_data.cc) 的 `DefaultRules` 和 `Evidence` 中。
- 奇门页按北京时间使用时家转盘拆补法。上下键前后移动一个时辰，长按确认随机抽盘。随机盘按上键回到当前时辰。短按确认切换栏目。

| 供电 | 同步与休眠 |
| --- | --- |
| 插电 | Wi-Fi 常连，每轮同步结束约 5 分钟后再同步 |
| 电池，07:00–23:00 | 每轮间隔约 15 分钟，联网时预取漫画，结束后关闭 Wi-Fi，页面之间轻睡，三键可唤醒 |
| 电池，23:00–07:00 | 深睡时保留画面并暂停同步。确认键、下键、插电或早上 7 点唤醒，夜间操作后约两分钟再睡 |

充电或满电待机时绿灯常亮。时段取决于设备校时。夜间上键不能唤醒深睡。

## 安装与回退

下载 Release 中的 ZIP，解压后在对应目录打开终端。下面使用 esptool 5.x，以 Windows 的 `COM7` 为例，请替换成实际端口。使用数据线，关闭占用端口的串口工具并保持稳定供电。刷写失败时可参考 [NOTE4 开发指南](https://wiki.zectrix.com/zh/software/note4-development-guide) 进入下载模式。

### 1. 核对设备并备份

```sh
python -m pip install "esptool>=5,<6"
python -m esptool --chip esp32s3 --port COM7 flash-id
python -m esptool --chip esp32s3 --port COM7 -b 460800 read-flash 0x0 0x1000000 my-note4-backup.bin
```

确认备份为 16,777,216 字节，另行保存。备份可能含凭据和个人数据，请勿公开。用 PowerShell 的 `Get-FileHash -Algorithm SHA256 文件名` 校验下载的 ZIP 及解压出的镜像。以下两种方式只选一种。

### 2A. 首装

仅在接受清除所有已有内容后，使用 `EchoNOTE4-FirstInstall.zip` 中的完整镜像。镜像从 0x0 开始，首次启动使用应用分区 0x20000。

```sh
python -m esptool --chip esp32s3 --port COM7 -b 460800 write-flash 0x0 echo-note4-full-flash.bin
```

### 2B. 已装 Echo 独立固件的设备升级

仅适用于分区表与 [partitions.csv](partitions.csv) 一致的设备。使用 `EchoNOTE4-Update.zip`，**只写当前运行 Echo 的应用分区**。从启动串口日志的 `Loaded app from partition at offset` 确认地址。无法确认时请暂停。不要擦除 Flash，也不要把应用文件写到 0x0。

使用本页首装镜像且当前仍从 0x20000 启动的设备运行以下命令。

```sh
python -m esptool --chip esp32s3 --port COM7 -b 460800 write-flash 0x20000 echo-note4-app.bin
```

若已核实 Echo 当前从 0x610000 启动，将命令中的 0x20000 改为 0x610000。不要连续写两个分区。升级保留 NVS 内的配网、授权和手动打卡记录。

### 3. 配网和授权

手机连接屏幕显示的 `Echo-NOTE4-XXXX` 开放热点，在可信环境下打开 `http://192.168.4.1`，填写 2.4 GHz Wi-Fi 信息。重启联网后按屏幕提示在浏览器中授权自己的 Echo 账号。配网热点仅用于首次配置。不要分享设备码、令牌或配置备份。

### 回退

恢复只适用于同一台设备的完整备份，会覆盖备份之后的配置与记录。请在备份所在目录运行。

```sh
python -m esptool --chip esp32s3 --port COM7 -b 460800 write-flash 0x0 my-note4-backup.bin
```

## 从源码构建

使用 ESP-IDF 5.4.5，在已加载 IDF 环境的终端进入 `firmware` 目录。安装 Pillow 并下载 [Noto Sans CJK SC Regular](https://github.com/notofonts/noto-cjk/raw/main/Sans/OTF/SimplifiedChinese/NotoSansCJKsc-Regular.otf)。发布构建使用的 OTF 文件 SHA-256 为 `2c76254f6fc379fddfce0a7e84fb5385bb135d3e399294f6eeb6680d0365b74b`。

```sh
python -m pip install Pillow
python tools/desktop_fonts.py NotoSansCJKsc-Regular.otf
idf.py build
```

应用产物为 `build/note4-echo-native.bin`。字库由脚本生成。奇门数据表已包含在源码中。公开版本不预置个人 Wi-Fi、Echo 令牌或课时记录。公开版采用 Noto Sans CJK SC，字形和换行可能与自用版有所差异。

- 屏幕驱动来自 [ZECTRIX 参考项目](https://github.com/itopinion/zectrix-note4-epd-demo)，保留 [MIT 许可](components/zectrix_epd/LICENSE)。
- 字体子集基于 Noto Sans CJK SC，Copyright 2014–2021 Adobe (http://www.adobe.com/). Noto is a trademark of Google Inc. [SIL Open Font License 1.1](tools/OFL.txt)。
