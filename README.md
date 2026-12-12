# esp32s3 canbus sensor penumatics extension board

这块扩展板配合 ESP32-S3 N16R8 使用，提供 **12 路 24 V 气动电磁阀输出、4 路光电门输入和经典 CAN 通信**。固件内置 Wi-Fi 热点和中文控制台，手机或电脑连接后即可逐路试阀、查看光电门触发次数和收发 CAN 帧。

## 气动驱动

每路电磁阀由独立的 N 沟道 MOSFET 做低边开关。线圈正端接阀座的 2 脚（+24 V），负端接 1 脚（开关端）。GPIO 输出 HIGH 时，MOSFET 导通，电流流经线圈。输出 LOW 时，线圈断电，驱动器内置的钳位电路限制关断瞬间的电压尖峰。频繁开关会增加驱动器发热，建议用开关或定时脉冲控制。

固件启动时先将 12 路输出置为 LOW。网页显示的是线圈通电指令，判断气缸是否到位还需要传感器反馈。

- **手动通电**会保持到收到断电指令或板子复位。关闭网页后仍会保持通电。
- **定时脉冲**由 ESP32 独立计时，最长 10 秒。同一通道收到新指令后会覆盖原定时。点击「全部断电」可同时关闭所有通道并取消定时。
- **双电控气缸**需要按实际配对关系在控制逻辑中加入互锁，避免两个方向的线圈同时通电。当前固件将 12 路视为独立输出。

## 编程接口

| 功能 | GPIO（按通道顺序） | 固件约定 |
| --- | --- | --- |
| 阀 1–6 | 1、2、4、5、6、7 | HIGH 通电，LOW 断电 |
| 阀 7–12 | 12、13、14、15、16、21 | 网页及 HTTP 接口从 1 编号，`ValveBank::set()` 从 0 编号 |
| 光电门 1–4 | 8、9、10、11 | LOW 触发，稳定 5 ms 后更新状态 |
| 板载 RGB LED | 默认 48，DevKitC-1 v1.1 用 38 | 光电门 1 触发时亮蓝，释放后熄灭 |
| 经典 CAN | TX 17、RX 18 | TWAI 正常模式，默认 500 kbit/s，支持标准帧和扩展帧 |

光电门由板端独立采样。网页每次收到响应后间隔 50 ms 再读取光电门，整板状态约每半秒更新。快速遮挡再移开时，可用累计触发次数确认事件。短于采样或去抖时间的信号可能被略过。

## 烧录与连接

Arduino 要求项目文件夹和主程序同名。克隆时指定文件夹名，或下载后将文件夹改名为 `esp32-ext-pneu-sensor`。

```sh
git clone https://github.com/Steven-ZYC/esp32s3-canbus-sensor-penumatics-extension-board.git esp32-ext-pneu-sensor
```

1. 用 Arduino IDE 2 打开 [esp32-ext-pneu-sensor.ino](esp32-ext-pneu-sensor.ino)。选择 **ESP32S3 Dev Module**。固件已用 Arduino-ESP32 4.0.0 编译通过。
2. 选择 **16MB Flash**、**OPI PSRAM**、**QIO 80MHz** 和 **16M Flash (3MB APP/9.9MB FATFS)** 分区。使用原生 USB 口时开启 USB CDC On Boot。选择串口并上传。
3. USB 单独供电可测试网页。测试扩展板外设时，拔下 USB 后从 XT60 接入 24 V。仅用 USB 时，光电门可能全部显示触发，蓝灯也可能误亮。首次试阀前先断开气源，核对通道。
4. 连接热点 **ESP32-Pneu**，使用 [BoardConfig.h](BoardConfig.h) 中的 `password`，打开 [控制台](http://192.168.4.1/)。热点内的客户端均可控制设备，部署前请自定义密码。

## 代码与调用示例

[BoardConfig.h](BoardConfig.h) 集中配置引脚、热点、去抖时间、脉冲上限和 CAN 速率。[ExpansionBoard.h](ExpansionBoard.h) 中的 `ValveBank`、`GateBank` 和 `CanBus` 分别管理阀、光电门和通信。[主程序](esp32-ext-pneu-sensor.ino) 负责后台任务与 HTTP 路由，[Dashboard.h](Dashboard.h) 包含网页。

`GET /api/status` 返回整板状态和最近记录。`valves`、`gates`、`levels` 分别表示阀通电、光电门触发、GPIO 高电平位图，最低位对应通道 1。`GET /api/gates` 只返回光电门状态、原始电平和累计触发次数 `gateCounts`。

控制请求使用 POST 表单和请求头 `X-Board-Control: 1`。例如，让阀 3 通电 250 ms 后自动断电。

```sh
curl -H 'X-Board-Control: 1' -d 'channel=3&action=pulse&ms=250' http://192.168.4.1/api/valve
```

同一路由支持 `action=on` 或 `action=off` 加通道号，以及无需通道号的 `action=allOff`。向 `/api/can` 提交 `format=std` 或 `ext`、十六进制 `id` 和 0–8 字节的连续十六进制 `data`。`TX queued` 表示请求已入队，实际收发结果可结合错误计数和对端记录核对。
