# Echo × NOTE4

将 WithEcho 的待办、日记漫画、日常洞察和月课表显示在 NOTE4 上。可使用 Windows 控制台、NAS 常驻服务，或直接在黑白 NOTE4 上运行独立固件。使用原厂推送时，同一台设备只连接一个服务，电脑预览模式可以与 NAS 并用。

[独立固件](firmware/README.md) · [Windows 下载与配置](#windows) · [NAS 部署](#nas--docker-compose) · [操作与判定](#操作与判定)

## 独立固件

[下载首装或升级包](https://github.com/yingling686/echo-note4/releases/tag/firmware-2026.12.23) · [查看安装步骤、六个版面和源码](firmware/README.md)

适用于 ZECTRIX NOTE4 黑白屏 ESP32-S3 N16R8，设备直接连接 WithEcho。支持两分钟轮播、月课表待核、奇门排盘、充电指示和电池夜间深睡。**不适用于 NOTE4C。首装会覆盖原厂系统及设备数据，请先完整备份。** 希望继续使用原厂局域网推送的用户可选择下面的 Windows 或 NAS 版。

## NOTE4 屏幕预览

每张图展示一屏 400 × 300 的画面。日记漫画取自实际日记，其余文字和打卡记录均为虚构示例。

| 待办清单 | 新待办提醒 |
| --- | --- |
| ![待办清单一页显示五条任务](docs/screens/tasks.png) | ![新待办提醒弹窗](docs/screens/alert.png) |
| **日记漫画** | **日常** |
| ![日记漫画第一屏](docs/screens/diary.png) | ![日常摘要末尾显示分类标签](docs/screens/daily.png) |
| **月课表** | **今日进度 · Windows** |
| ![月课表中的上课和待核对标记](docs/screens/classes.png) | ![晨间运动的当日进度](docs/screens/today.png) |
| **本周统计 · Windows** | **月历打卡 · Windows** |
| ![每日阅读时长柱状图](docs/screens/week.png) | ![晚间练习的月历打卡记录](docs/screens/month.png) |

## Windows

在 [Windows 与 NAS 发布页](https://github.com/yingling686/echo-note4/releases/tag/v1.0.0) 下载 `EchoNOTE4-Windows.zip`，解压后运行 `EchoNOTE4.exe`。首次使用点击「登录 Echo」，在浏览器中授权。先预览版面，再输入 NOTE4 局域网地址并点击「连接设备」。如果正在运行 NAS 版，请先停止 NAS 项目。

可独立开关版面和提醒，新增今日进度、本周统计、月历打卡三种模板，设置关键词、完成词、排除词、重复星期、时间窗口、单次或累计时长。示例默认关闭。详见 [Windows 使用说明](desktop/使用说明.md)。

### 版面开关

![控制台左侧预览待办清单，右侧选择参与轮播的版面](docs/screens/switches.png)

<details>
<summary>查看打卡页和课时设置</summary>

### 打卡页

![打卡页列表与本周统计预览](docs/screens/habits.png)

### 课时设置

![八节课的时段设置与月课表预览](docs/screens/periods.png)

| 自定义打卡规则 | 单节课规则 |
| --- | --- |
| ![设置每日阅读的关键词、时段和时长](docs/screens/rule.png) | ![调整单节课和跨节的打卡时长](docs/screens/period-rule.png) |

</details>

## NAS / Docker Compose

根目录为 NAS 版。使用容器内的 Rust 设备桥，构建时需要访问 Debian、Rust 和 Python 软件源。建议在 Linux 或群晖上使用 host 网络，保持设备待机 Wi-Fi 开启。

1. 克隆仓库，将 `.env.example` 复制为 `.env`，填写 `NOTE4_TARGET`，可使用 IPv4 地址、IPv4 加端口或设备 ID。将 `ECHO_HOME` 设为仅自己可访问的持久目录。默认是项目下的 `private`。不要使用公开共享目录。
2. 如要修改课表，复制 `schedule.json` 为 `schedule.local.json`，在 `.env` 中设置 `SCHEDULE_FILE=./schedule.local.json`。星期一至日用 1 至 7 表示，单日最多八节课。时间按北京时间计算。
3. 在项目根目录运行以下命令，先构建镜像并获取设备授权码。

```sh
docker compose build
docker compose run --rm echo-note4 python -c 'import auth; auth.SCOPES="profile daily:read diary:read muse:read todo:read"; auth.device_start()'
```

按终端提示在浏览器确认设备码和只读权限。无需开通语音转写。完成后运行下列命令。若提示仍在等待授权，可在有效期内重复第一条。

```sh
docker compose run --rm echo-note4 python auth.py login --device-wait
docker compose up -d
docker compose logs --tail 30
```

切换到电脑控制前运行 `docker compose stop`。NAS 与 Windows 的设置、手动确认和授权分别保存，不会自动互传。日志、缓存、授权码和屏幕图片可能涉及隐私，请勿上传。

## 操作与判定

- 每页 2 分钟，空版面跳过。新待办只弹窗提醒，12 秒自动关闭，在 Echo App 内处理。
- 日记只自动播放最新一天的漫画，分屏平分 2 分钟。短按上下翻屏，长按上下切换日期，确认键切换栏目。
- 月课表按事件标题、摘要、时间段和收尾证据判断。问号表示需要核对，按上下选择，连续确认两次记录。打卡结果属于推断，不会写回 Echo。
- 回响已暂停。当前接入的数据源无法覆盖 App 的七类回响。Windows 的额外模板和版面设置不会改变 NAS 端。

## 从源码构建桌面端

Windows x64 需要 Python 3.12 或更新版本（包含 Tk）、Pillow、PyInstaller、Rust MSVC 工具链、Visual Studio C++ 构建工具和 CMake。已在 Python 3.14 上测试。

```powershell
python -m pip install Pillow pyinstaller
.\desktop\build.ps1
python -X utf8 test_bridge.py
```

构建脚本使用根目录的程序、认证脚本和示例课表，生成桌面版共享代码，编译设备桥并运行模拟测试。产物位于 `desktop/dist`。如有自定义课表，请保留根目录的标准示例供测试使用。

## 依赖

- WithEcho 授权和数据脚本取自 [官方 withecho-data](https://gitee.com/momentechai/withecho-claude-plugin/tree/936ec18f7a265c07e3f672a55c6606639a7bf571/skills/withecho-data)。
- [Zectrix SDK 许可证](sdk/LICENSE) 和 [Opus 许可证](sdk/LICENSES/Opus-COPYING.txt)。
