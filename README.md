# DReader (C++20 Win32 极简真·单文件小说阅读器)

本工程是对经典摸鱼小说阅读器 `DReader.exe` 的 **1:1 源码级重构**，采用纯原生 **C++20 + Win32 API** 实现，静态链接 CRT（`/MT`），**零外部依赖**（仅约 434 KB，不依赖 VC++ 运行库、不依赖 `zlibwapi.dll`），并且**将所有配置与书签数据直接保存进 `.exe` 文件自身末尾**，目录里永远只有一个可随时拷走的 `.exe` 文件。

## 直接下载（开箱即用）

- **最新单文件版下载**：前往 [Releases 页面](https://github.com/cx0256/DReader/releases/latest) 或直接点击下载 👉 **[DReader.exe](https://github.com/cx0256/DReader/releases/latest/download/DReader.exe)**（Windows x64，单文件绿色便携，下载后双击即用，不产生任何 `.ini` / `.lst` 垃圾文件）。

## 核心特性

- **真正单文件绿色便携**：
  - 不在目录生成 `Ebook.ini`、`Bookmark.lst`、`zlibwapi.dll` 等任何附属文件。
  - 状态通过 **PE Overlay（尾部附加块 `DRCFG002` + CRC32 校验）** 直接写入 `.exe` 自身；运行期间同时同步到同文件 NTFS ADS 备用流 (`DReader.exe:drstate`) 防断电/强杀丢进度；退出时后台静默将状态回写到 `.exe` 主流中，拷到 U 盘/压缩包/微信发给别人都能连同设置与书签一起带走。
  - 若 `.exe` 位于只读目录（如 Program Files 或受写保护 U 盘），自动无缝降级到 `%LocalAppData%\DReader\state.dat`。
  - 首次启动时若检测到同目录下存在旧版 `Ebook.ini` / `Bookmark.lst`，会自动以**只读**方式导入旧设置和书签，且不会修改或生成任何外部文件。
- **1:1 复刻原版界面与交互**：
  - 无边框悬浮阅读窗（默认 `746×166`，深灰底 `#303536` / 浅白字 `#ECECEA`）、支持透明背景（穿透文字周边）、一键半透明调暗、贴边/移出自动隐藏、窗口置顶、拖拽移动与边缘/页面调整。
  - 左上角 `≡` 抽屉面板：`小说目录` + `历史书签` 双标签页，双击跳转/切书，右键删除历史记录。
  - 完整右键菜单：`打开文件..`、`书签跳转..`（插入书签/历史书签/跳转页面/比率跳转）、`文本查找..`、`常规设置..`（自动翻页/页面调整/设置透明/窗口置顶/通用设置）、`退出..`。
  - 3 标签页 `通用设置` 窗口：`常规设置` / `热键设置`（交互式按键捕获） / `关于`。
  - 全局热键（默认 `1` 上页、`2` 下页、`` ` `` 老板键、`Alt+3` 调暗、`Alt+4` 存书签、`Alt+5` 历史书签）+ 鼠标中键老板键 + 前台滚轮翻页 + 阅读区左半上一页 / 右半下一页。
  - 支持拖放打开文件、命令行传参打开文件、单实例唤醒与切书（`WM_COPYDATA`）。
- **彻底根除原版所有历史 Bug**：
  - 原生 UTF-16 Unicode 渲染，完美支持中文、生僻字（GB18030 四字节）、韩文/日文/颜文字（如 `눈_눈`）。
  - 自动识别 UTF-32 LE/BE、UTF-8（带/无 BOM）、UTF-16 LE/BE、GB18030/GBK，自动归一化 `\r\n`/`\n`/`\r` 换行并识别二进制文件。
  - 内置纯 C++ ZIP + RFC 1951 DEFLATE 解压引擎，零 DLL 原生解析 `.epub` 电子书。
  - 智能目录识别：同时支持传统 `第X章/节/卷/回` 与现代数字编号章节（如 `1、脑子有病`）。
  - 64K 字符宽度缓存 + 极速 GDI 自动换行分页，9MB+ 超长篇小说秒开、切书零闪退。

## 目录结构（方便后续迭代）

```text
DReaderCpp/
├── build.bat                 # 一键编译脚本（MSVC 2022 x64 /MT 静态单文件）
├── res/
│   ├── dreader.ico           # 从原版提取的 4 分辨率应用图标 (16/32/64/256)
│   ├── app.manifest          # ComCtl32 v6 视觉样式与 DPI 声明
│   ├── resource.h            # 资源/菜单/控件 ID 常量
│   └── resource.rc           # Windows 资源脚本
└── src/
    ├── main.cpp              # 入口、单实例互斥与 WM_COPYDATA 转发、--commit 落盘子进程
    ├── config.h / .cpp       # AppConfig 配置结构与 Ebook.ini 兼容序列化
    ├── bookmark.h / .cpp     # 多书自动/手动书签存储与 Bookmark.lst 兼容序列化
    ├── storage.h / .cpp      # 单文件持久化引擎（PE Overlay + ADS + 退出回写 + 降级）
    ├── encoding.h / .cpp     # 多编码自动检测、解码与行尾归一化
    ├── epub.h / .cpp         # 零 DLL 纯 C++ ZIP/DEFLATE 与 EPUB 解析器
    ├── book.h / .cpp         # 书籍模型、快速分页排版、目录识别、全文查找
    ├── main_window.h / .cpp  # 主阅读窗口渲染、点击分区、透明/隐藏、热键与鼠标钩子、菜单
    ├── drawer.h / .cpp       # 左上角 ≡ 弹出抽屉（小说目录 / 历史书签）
    └── dialogs.h / .cpp      # 通用设置 3 标签页对话框 + 跳转/查找/翻页时间模态输入框
```

## 编译方式

本机安装 Visual Studio 2022 或 Build Tools（含 C++ 桌面工具集与 Windows SDK）后，直接双击或在命令行运行：

```bat
build.bat
```

产物位于 `build\DReader.exe`（单个独立可执行文件，无任何外部依赖）。
