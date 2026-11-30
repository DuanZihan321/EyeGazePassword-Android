# EyeGazePassword · Android 移植副本

OPPO A58 是 Android/ColorOS 手机，可以直接安装 APK。这个副本把桌面版移植成
Android App，**原来的桌面工程没有修改**。

## 技术路线

**Kotlin + OpenCV Android SDK（JavaCamera2View）+ C++/JNI + 原来的 GazeTracker**

- `app/src/main/cpp/core/` 直接复用桌面版的：
  - `GazeTracker.*`（Haar 人脸/人眼、视线、One Euro 平滑、眨眼）
  - `PupilDetector.*`（多阈值 + 连通域瞳孔检测）
  - `Password.*`、`Sha256.*`（加盐密码、锁定）
  - `Smoothing.h`
- `mobile_core.*` 把桌面 `main.cpp` 里的九宫格、dwell、密码、对中逻辑放到 C++；
- `jni.cpp` 给 Kotlin 提供 4 个接口：初始化、处理一帧、对中、重置；
- Kotlin `MainActivity` 用 OpenCV `JavaCamera2View` 取前置摄像头画面；
- 画面中的九宫格、检测框、瞳孔点、视线十字和进度条由 C++ 直接画在帧上，
  再交给 `JavaCamera2View` 显示；Kotlin 只负责按钮、权限和状态文字。

## 功能

- 前置摄像头实时预览
- 人脸框、眼睛框、瞳孔红点、视线十字
- 3×3 九宫格 + dwell：5 帧投票、25 帧选中、离开 -2 回退
- 密码模式：默认密码 `1234`，密码文件在 App 私有目录，连续错误 3 次锁定 30 秒
- 眨眼关闭密码结果提示
- “对中”按钮：注视画面中心约 1 秒修正坐姿偏移
- “重置”按钮：清空当前 PIN/提示
- 和桌面端共用同一份 `GazeTracker`/`PupilDetector` C++ 源码（任务 6 加分项）

## 在你电脑上构建（Windows 即可）

### 1. 安装 Android Studio

从 Android 官网安装最新 Android Studio。第一次启动会安装 Android SDK；
在 SDK Manager 里确认安装了：

- Android SDK Platform 34
- CMake
- NDK（任一新版本即可）

### 2. 下载 OpenCV Android SDK

从 OpenCV 官网 Releases 或 SourceForge 下载 `opencv-4.x.x-android-sdk.zip`
（4.10 / 4.13 都可以，C++ 核心用的是 OpenCV 4.x 通用接口）。

解压后找到：

```
OpenCV-android-sdk/
└── sdk/
    ├── build.gradle
    ├── java/
    └── native/
```

把整个 **`sdk` 文件夹**复制到本工程根目录，**保持目录名 `sdk` 不变**，最终结构：

```
EyeGazePassword-Android/
├── app/
├── sdk/              <- 就是 OpenCV 的 sdk 文件夹
│   ├── build.gradle
│   ├── native/jni/OpenCVConfig.cmake
│   └── ...
├── build.gradle
└── settings.gradle
```

> Gradle 里仍然用 `:opencv` 这个模块名，但它的实际目录是 `sdk/`
> （OpenCV 的 CMake 配置会按 `sdk/native/3rdparty` 找库，目录名不能改）。

### 3. 打开工程并同步

用 Android Studio 打开 `EyeGazePassword-Android` 目录，等待 Gradle 同步。
工程已经带了 Gradle 8.7 的 wrapper，第一次同步会下载 Gradle；如果网络下载失败，
可以在 Android Studio 的 Gradle 设置里改用本机内置/已安装的 Gradle。
如果 OpenCV 模块报 Gradle 错误（老版本 SDK 常见），打开 `sdk/build.gradle`，
在 `android {}` 里补上/修改：

```groovy
namespace 'org.opencv'
compileSdk 34
defaultConfig {
    minSdkVersion 26
    targetSdkVersion 34
}
compileOptions {
    sourceCompatibility JavaVersion.VERSION_17
    targetCompatibility JavaVersion.VERSION_17
}
```

然后点 Android Studio 的 **Sync Now**。

> 如果 `find_package(OpenCV)` 报找不到，确认 `sdk/native/jni/OpenCVConfig.cmake`
> 存在，并且 `app/src/main/cpp/CMakeLists.txt` 里的 `OpenCV_DIR` 路径指向它。

### 4. 连接 OPPO A58

1. 手机：设置 → 关于手机 → 版本信息，连续点击“版本号”7 次；
2. 设置 → 系统设置 → 开发者选项 → 打开“USB 调试”；
3. USB 连接电脑，手机上允许调试；
4. Android Studio 顶部选择你的 OPPO 设备，点 Run。

如果只想装 APK：

- Android Studio 菜单 **Build → Build Bundle(s) / APK(s) → Build APK(s)**；
- 生成的文件在 `app/build/outputs/apk/debug/app-debug.apk`；
- 把 APK 发到手机，点击安装，允许“安装未知应用”。

### 5. 首次运行

- 允许相机权限；
- 画面出现后点“对中”，注视画面中心约 1 秒；
- 默认密码 `1234`，点“切换密码模式”，依次凝视 1、2、3、4；
- 密码文件保存在 App 私有目录，重装 App 会重新生成默认密码。

## 目录结构

```
EyeGazePassword-Android/
├── app/src/main/
│   ├── java/com/example/eyegazepassword/
│   │   ├── MainActivity.kt       相机、权限、按钮
│   │   └── GazeJNI.kt            JNI 声明
│   ├── cpp/
│   │   ├── mobile_core.*         九宫格/dwell/密码/对中（C++）
│   │   ├── jni.cpp               JNI 接口
│   │   ├── CMakeLists.txt
│   │   └── core/                 复用的 GazeTracker 等核心
│   ├── assets/haarcascades/      17 个 Haar xml
│   ├── res/                      布局、状态栏、按钮
│   └── AndroidManifest.xml
├── app/build.gradle
├── build.gradle
├── settings.gradle
└── README.md
```

## 已知限制

- 当前电脑没有 Android Studio/SDK/NDK，也下载不了 OpenCV Android SDK，
  所以**这个 Android 工程还没有在这里实际编译**；C++ 核心与桌面版逐文件一致，
  但 Kotlin/Gradle/OpenCV 模块需要你在 Android Studio 里同步验证。
- 默认只编译 `arm64-v8a`（OPPO A58 是 64 位）。如果安装时报 ABI 不匹配，
  在 `app/build.gradle` 的 `abiFilters` 里加上 `'armeabi-v7a'`。
- `minSdk 26`，OPPO A58 的 Android/ColorOS 版本远高于这个要求。
- 9 点标定 UI 和修改密码 UI 暂未接入；目前用“对中”按钮和默认密码 1234，
  C++ 的 `GazeCalibrator`/`setNewPin` 在桌面版里已有实现。
- 状态文字由 native 返回，是英文（`PIN ****`、`ACCESS GRANTED` 等），
  按钮和界面标题是中文；如果希望全中文，可以在 Kotlin 里做映射。
- 本工程只使用前置摄像头；画面会做水平镜像，和桌面版的自拍视角一致。

## 报告里可以写

- Android 端用 Kotlin + OpenCV JavaCamera2View 取流，JNI 调用同一份 C++ 算法核心；
- 九宫格 dwell（5 帧投票、25 帧 dwell、进度回退）和密码锁定逻辑在 native 层实现；
- 真机截图：预览+检测框、九宫格进度、`ACCESS GRANTED`、`WRONG PASSWORD`；
- 和桌面端同一段 `GazeTracker`/`PupilDetector` 源码对比，说明算法与 UI 解耦。
