# 拾剪 1.2

轻量的 Windows 截图与剪贴板工具。支持本地搜索、一键复制和图片拖放。

[![下载 Windows 版 EXE](docs/download-windows.svg)](https://github.com/gao61829/ShiJian/releases/latest/download/ShiJian.exe)

适用于 **Windows 10 / 11（x64）**。双击 [ShiJian.exe](https://github.com/gao61829/ShiJian/releases/latest/download/ShiJian.exe) 即可运行，无需安装。

[便携 ZIP（含说明）](https://github.com/gao61829/ShiJian/releases/latest/download/ShiJian-Windows-x64.zip) · [所有版本](https://github.com/gao61829/ShiJian/releases) · [使用说明](dist/使用说明.txt)

## 快速使用

按 **Ctrl + Alt + V** 打开拾剪。点 **文字** 或按 **Ctrl + 3** 查看文字剪贴板。滚轮、触控板、滚动条或在文字上按住鼠标上下拖动都能浏览。收起再唤出时会记住本次运行中选择的分类，回到该分类最新一条。重新启动程序时默认显示全部。

![文字剪贴板，使用合成样本](verification/text.png)

- 点每段右侧的**复制图标**，复制整段并保留窗口。对勾表示已复制。点垃圾桶并确认可删除该条记录，移除文件夹里的截图只会隐藏列表项。
- 文字预览最多显示三行，点击「全文」可展开。选中记录后按空格预览，按 Esc 返回。全文中可以选中部分文字按 Ctrl + C。搜索时，长文会显示命中位置附近的内容。
- 直接输入关键词搜索，方向键选择。按 Enter 复制并收起，再在目标里按 **Ctrl + V**。Ctrl + 1 到 Ctrl + 4 切换全部、图片、文字、收藏，Ctrl + D 收藏，F1 查看帮助。

在[全部](verification/history.png)或[收藏](verification/favorites.png)中按住图片直接拖出。切到[图片](verification/images.png)后，左侧图片行和右侧预览也能拖出。目标可以是文件夹或支持接收图片的聊天框、上传区域。原图和系统剪贴板保留，途中按 Esc 可取消。

单击混合列表的图片或图片页右侧的预览可放大，滚轮缩放，双击切换原始比例和适应窗口。缩放后，普通拖动平移，**Ctrl + 拖动** 将图片拖出。右键有原文件的截图可以复制为附件或复制路径。

## 数据从哪里来

- 默认读取当前账户的 Windows 截图文件夹。文件夹可切换或关闭，仅读取直接子文件中的本地 PNG、JPEG 和 BMP。原图按最后修改时间显示，现有截图不会被批量复制。文件夹中的收藏是索引，原文件移动后可能不再显示。
- 启动后通过 [Windows 剪贴板通知](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-addclipboardformatlistener) 接收新复制的 Unicode 文字和 PNG 或常规 24/32 位 DIB 图片。文件复制不会自动导入。没有持久化的旧剪贴板内容无法补录。
- 拾剪不上传数据。新剪贴板记录的正文和图片使用 [Windows DPAPI](https://learn.microsoft.com/windows/win32/api/dpapi/nf-dpapi-cryptprotectdata) 对当前用户加密后写入 `%LOCALAPPDATA%\ShiJian\history.sqlite`。记录时间、类型、大小、文件夹选择和收藏或隐藏的路径属于元数据。用户账户自身可访问这些数据。导出的 PNG 和原图仍是普通文件。
- 有原文件时，拖动直接引用该文件。只有剪贴板记录、没有可用原文件时，拖出才会在 `%LOCALAPPDATA%\ShiJian\DragCache` 生成临时的未加密 PNG。取消时立即尝试删除。成功拖出后，为兼容延迟读取文件的应用，约 30 分钟后或正常退出时清理。若临时文件被占用，可能延后清理。接收方保存的副本由接收方管理。
- 程序识别[系统约定的排除历史标记](https://learn.microsoft.com/windows/win32/dataxchg/clipboard-formats#cloud-clipboard-and-clipboard-history-formats)。有些应用不会标记敏感内容，复制密码、令牌或验证码前请暂停。暂停剪贴板记录和显示截图文件夹可分别控制。
- 未收藏剪贴板记录默认保留 200 条，可以切换为 50 或 500 条。另有 96 MiB 内容和其中 4 MiB 文字的预算，超限时从旧记录开始清理。收藏独立保留，上限为 100 条、96 MiB，其中最多 4 MiB 文字。单条文字为 256 KiB UTF-16，压缩图片最多 16 MiB。图片解码最多 25,165,824 像素，原始文件最多 64 MiB。文件夹单次列出至多 20,000 张本地图片。
- 记录按带密钥的内容摘要去重。系统截屏写入的图片和相近 20 秒内的剪贴板图片会按解码像素核对，完全匹配后合并显示。文件路径、大小和时间对应的匹配标记会在重启后复用。剪贴板记录可独立于原图留存。同一截图重新压缩、改变透明度或隔很久另存时可能显示为两项。
- 文件夹记录的“隐藏”只改变列表。清空未收藏的剪贴板记录不会删除文件夹中的原图，也不会清空 Windows 当前剪贴板。同一张图如果还在文件夹中，就仍能显示。
- 搜索范围包括已收录的文字、截图文件名及显示日期。不做 OCR。退出程序或暂停期间的剪贴板变化不记录。若多个程序争用剪贴板，或者有连续更新先于 Windows 通知被处理，可能错过其中一项。

## 实现

C++17、Win32、WIC、系统 SQLite、GDI/GDI+，单进程与一个后台工作线程。没有服务器、网络客户端、浏览器运行时或安装依赖。仅在用户主动开启登录启动时写入当前用户的 Run 项。

- [窗口和消息](src/window.inl) 管理 DPI、热键、托盘生命周期、目录变更通知及键盘操作。
- [历史记录](src/history.hpp) 管理容量、目录索引、收藏和去重。[数据库](src/database.hpp) 封装系统 WinSQLite、DPAPI 以及 HMAC-SHA256。
- [剪贴板适配](src/clipboard.hpp) 和 [图片处理](src/pictures.hpp) 处理常见的 Windows 位图、PNG、原文件引用及 WIC 缩放。
- [鼠标操作](src/drag.inl) 和 [拖放数据源](src/drag.hpp) 使用 Windows OLE，向接收方提供文件、PNG 和 DIB。仅允许复制，按需提供图像数据。拖动时使用现有缩略图或预览生成小图。
- [工作队列](src/worker.hpp) 将写入和回拷排在缩略图前。关闭面板会取消无用预览，清空缩略图、文字及当前查看的大图。目录变更仅在面板显示时监听。
- [文字和混合列表](src/stream.inl) 按窗口宽度测量摘要，记录各行在原文中的位置，按可见区域绘制。全列表共享滚动视图，按下到松开之间数据变化会取消该次按钮操作。
- [显示层](src/view.inl) 使用原生控件。缩略图只针对可见范围请求，缓存上限 32 张。适应窗口时仅请求显示尺寸的图片。查看原始尺寸或复制原图时会暂时增加内存。

在设计历史列表和托盘工作流时参考了 [Ditto](https://github.com/sabrogden/Ditto) 与 [CopyQ](https://github.com/hluk/CopyQ)。本项目独立实现，未打包这些软件或其代码。

## 构建与检查

运行程序无需开发环境。自行构建需要 64 位 MinGW-w64 的 g++、windres 和 dlltool，已用 GCC 8.1.0 验证。图标已包含在源码中。

```powershell
.\build.ps1
```

运行完整回归还需要 objdump、Python 3 和 Pillow。检查会重建程序，并在 build 下生成可丢弃的样本和隔离数据库。图像测试使用合成数据。真实截图目录只枚举元数据和数量。剪贴板读写在专用窗口站内进行，隔离失败即终止。热键探测需交互桌面，仅尝试短暂注册和释放三组按键。

```powershell
.\verify.ps1
```

程序正在运行时，可用 `.\build.ps1 -Stage` 或 `.\verify.ps1 -Stage` 将本次构建输出到 `build\ShiJian.exe`。手动升级时从托盘菜单退出旧版本，再替换同一位置的程序并启动。历史和设置保存在独立的数据目录。

本次测试的数据、内存口径和覆盖边界见 [验证说明](verification/说明.md) 和 [原始结果](verification/checks.txt)。
