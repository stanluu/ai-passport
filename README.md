# Remote Hub

FoloToy AI Passport 多应用固件。开机进入应用启动器，用 UP/DOWN 选应用，OK 打开，在应用里长按 OK 回到启动器。

## 应用

### Video Remote（刷抖音遥控器）

设备作为 BLE 蓝牙键盘+鼠标（HID）连接手机，用侧边按键翻视频：

| 按键 | 动作 |
| --- | --- |
| DOWN | 下一个视频 |
| UP | 上一个视频 |
| OK 短按 | 切换模式 |
| OK 长按 | 返回启动器 |

三种模式：

| 模式 | 发送内容 | 适用 |
| --- | --- | --- |
| SWIPE（默认） | 鼠标左键按下并上下拖动，模拟手指上划/下划，松开后指针移回原位 | Android；iPhone 需打开「辅助触控」才响应鼠标 |
| WHEEL | 鼠标滚轮 | 支持滚轮翻页的 App |
| ARROW KEYS | 键盘方向键 ↓ / ↑ | 支持键盘翻页的 App |

### 配对

1. 打开 Video Remote，屏幕显示 `Pair "Folo Remote" on phone`。
2. 手机「设置 → 蓝牙」里点 `Folo Remote` 配对。
3. 状态点变绿显示 `Connected` 后即可使用。配对信息保存在设备 NVS 里，重启后手机会自动重连。

如果手机删除了配对而设备仍记着旧配对，重新配对时设备会自动丢弃旧记录。

### Find My（借用苹果查找网络定位）

设备在后台广播 [OpenHaystack](https://github.com/seemoo-lab/openhaystack) 格式的 Find My 信标，路过的 iPhone 会把加密后的位置上传到苹果服务器，再用 [Macless-Haystack](https://github.com/dchristl/macless-haystack) 的服务端和 App 取回并解密。

- 信标在启动器和 Find My 页面时一直广播；打开 Video Remote 时暂停，退出后自动恢复。
- Find My 页面显示信标状态和广播地址。
- 只用于定位自己的设备，不绕过苹果的防跟踪提醒。

写入密钥（私钥不进仓库、不进固件）：

```bash
python3 generate_keys.py -p PASSPORT          # 来自 Macless-Haystack release
esptool --chip esp32c3 -p <端口> write-flash 0x7f0000 output/PASSPORT_keyfile
```

`output/PASSPORT_devices.json` 含私钥，导入 Macless-Haystack App，妥善保管。密钥分区（`findmy`，0x7f0000）不在合并固件的写入范围内，重新刷固件不会抹掉密钥。

## 添加新应用

1. 新建 `main/app_<name>.c`，实现 `main/app.h` 里的 `app_t` 接口。
2. 在 `main/app.h` 声明 `extern const app_t APP_<NAME>;`。
3. 加到 `main/main.c` 的 `APPS[]`，并把源文件加入 `main/CMakeLists.txt`。

## 代码结构

| 文件 | 作用 |
| --- | --- |
| `main/main.c` | 板级初始化、启动器、按键分发 |
| `main/launcher_nav.c` | 启动器选择与应用开关状态（主机测试覆盖） |
| `main/ui_theme.c` | 深色主题、标题栏和右上角电量 |
| `main/app_remote.c` | 遥控器页面与发送任务 |
| `main/ble_hid.c` | NimBLE HID 外设（键盘报告 1 + 鼠标报告 2）、电池和设备信息服务 |
| `main/hid_gesture.c` | 动作 → HID 报告序列（主机测试覆盖） |
| `main/findmy.c` | Find My 信标：从 `findmy` 分区读公钥并广播 |
| `main/findmy_adv.c` | 公钥 → 信标地址和广播数据（主机测试覆盖） |
| `main/app_findmy.c` | Find My 状态页 |

## 构建与验证

```bash
./tools/validate.sh --static    # 仓库检查 + 主机测试
./tools/validate.sh --firmware  # 需要 ESP-IDF 5.5.3
```

开发规范见 [AGENTS.md](AGENTS.md)。
