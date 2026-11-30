# 安卓桥接 App

已验证版本：0.5。连接方式为手机主动连接已配对的 CC700 Pro，使用 Android 媒体会话读取和控制播放。连接建立后，蓝牙前台服务在锁屏时也可运行。

构建需要 Bash、支持 `javac --release 8` 的 JDK、Android SDK Platform 35、Build Tools 35.0.0 和 `zip`。请先把 `ANDROID_HOME` 设为本机 Android SDK 目录，再执行：

```sh
bash android/build.sh
```

调试 APK 输出到 `android/out/cc700pro-music-test.apk`。脚本会在本机创建调试签名密钥；`android/out/` 整个目录应保持私有。用不同密钥构建的 APK 不能覆盖安装同包名的旧版。

```sh
adb install android/out/cc700pro-music-test.apk
```

码表联调使用「连接已配对的 CC700 Pro」。App 的「开启蓝牙联调」入口会广播测试服务，用于独立 ESP32-S3 验证板。
