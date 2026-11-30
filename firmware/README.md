# 码表端开发

项目保留了独立验证工程，以及针对指定原厂应用镜像的扩展构建器。原厂应用版本字符串为 `CC700Pro_1.9_V1.905-dirty`；测试机菜单曾显示 V1.906。请以构建器验证的原厂分区 SHA-256 为准，菜单版本相同不代表兼容。

## 验证工程

准备 ESP-IDF 5.5.4 和 LVGL 8.4.0 源码，进入 ESP-IDF 环境并设置 `LVGL_DIR` 为包含 `lvgl.h` 的目录。然后在本项目根目录运行：

```sh
IDF_TARGET=esp32s3 idf.py -C firmware/bench \
  -B "$PWD/firmware/bench/build-bluedroid" \
  -D SDKCONFIG="$PWD/firmware/bench/sdkconfig.bluedroid" \
  -D SDKCONFIG_DEFAULTS=sdkconfig.bluedroid.defaults build
```

验证工程使用虚拟显示，不含码表的显示、触摸、导航或传感器驱动，只能用于独立 ESP32-S3 测试板。安卓 App 在测试板联调时使用「开启蓝牙联调」。控制台支持 `i` 查看状态、`p`／`n` 上一首／下一首、`t` 播放／暂停。

## 构建码表实验镜像

使用**自己设备升级前保留的原厂全量备份**。备份只在本机读取，不应随源码或问题报告分发。脚本会检查备份大小、分区表、基线 OTA 状态及原厂应用 SHA-256，不匹配时停止。

```sh
mkdir -p firmware/out
python3 firmware/build_stock_ride_demo.py "$STOCK_BACKUP" \
  firmware/out/ride-music-all-modes-power.bin \
  --bluedroid firmware/bench/build-bluedroid/compile_commands.json \
  --incoming-link --power-key-controls
```

`STOCK_BACKUP` 指向本机的备份文件。确保 Xtensa ESP32-S3 工具链在 PATH，或使用 `--tool-prefix` 指定工具前缀；输出路径必须尚不存在。需要检查蓝牙事件时可另加 `--trace-bluetooth`。

输出是实验应用镜像，不是顽鹿 App 的升级包。使用实机前需独立确认目标机的分区布局、启动槽和回退方案；本包不提供通用刷机、启动记录或设备备份文件。

### 模块

- `music_link.c` 解析播放数据，提供播放器指令接口。
- `music_bluedroid.c` 在骑行记录中处理音乐蓝牙连接、播放状态及指令。
- `stock_ride_music_demo.c` 将电源键接入骑行状态，为特定自定义模式追加音乐页。
- `stock_music_view.c` 在原厂界面中显示歌曲信息和控制按钮。
