# 文件归集器 (FileGather)

[简体中文](README.md) | [English](README.en.md) | [Español](README.es.md) | [Português](README.pt.md) | [Français](README.fr.md) | [Deutsch](README.de.md) | [日本語](README.ja.md) | [한국어](README.ko.md)

[![Version](https://img.shields.io/badge/version-0.2.2-blue.svg)](https://github.com/bg2foa/FileGather/releases)
[![Platform](https://img.shields.io/badge/platform-Windows%20x64%20%2F%20x86-lightgrey.svg)](#)
[![Language](https://img.shields.io/badge/language-C%2B%2B17-00599C.svg)](#)
[![License](https://img.shields.io/badge/license-GPL--3.0-blue.svg)](LICENSE)

**文件归集器（英文名 FileGather）** 是一款面向 Windows 平台的极简黑白蓝扁平风格文件归集工具。基于原生 C++17 与 Win32 API 静态编译，单文件零外部运行库依赖，提供直观的左右双栏图形界面（GUI）、支持自动化脚本的命令行接口（CLI），以及简中、繁中、英文、法语、德语、日语、朝鲜语、葡萄牙语、俄语、西班牙语十语本地化适配。

---

## 核心特性

- **手机存储空间接入与双向归集（USB / MTP）**：当手机通过 USB 连接至电脑（支持安卓 MTP「传输文件」模式、iPhone 便携设备及 U 盘/SD 卡大容量存储模式）时，左侧「来源文件夹」与右侧「目标文件夹」均可直接选择、浏览、新建文件夹并读写手机存储空间，支持电脑与手机之间、以及手机内部或双手机之间的批量移动与复制归集；界面自动监听设备插拔状态，亦支持在 CLI 中直接传入 `mtp://手机名/存储名/子目录` 路径。
- **同类型文件归集**：将来源文件夹（可选择包含所有子文件夹递归扫描，或仅扫描当前文件夹）中符合指定类型的文件，批量**移动（剪切）**或**复制**归集至目标文件夹（支持来源文件夹与目标文件夹相同）。
- **灵活的文件类型与扩展名配置**：内置图片图像、视频文件、音频文件、文档办公、压缩文件、程序安装包、代码与配置、所有文件等常用预设类别（支持多类别勾选），并支持勾选「其他」自定义输入扩展名（占位提示统一为「例如：.jpg, .png，用英文逗号隔开」，支持输入英文字母、数字、`.`、英文逗号 `,` 与空格）。
- **完善的重名与存放策略**：
  - **重名处理**：支持自动编号（`文件名 (1).ext`）、跳过已存在文件、仅覆盖较新文件、直接覆盖目标文件；
  - **存放结构**：支持平铺至目标目录或按扩展名自动创建子目录分类存放；
  - **安全边界**：当目标目录位于来源目录内部时自动跳过目标子树防死循环；当来源与目标相同时自动跳过已位于目标目录的文件防止自覆盖；支持移动后自动清理来源子目录中的空文件夹、跳过同名同大小文件以及运行中安全取消。
- **极简扁平化 3:2 固定界面与十语本地化**：以黑白蓝三色为主，仅警告、报错与停止操作使用红色点缀；固定 3:2 宽高比且不可缩放、无最大化按钮；默认简体中文，支持通过右上角「语言」下拉菜单在「跟随系统 / Follow System」以及简体中文、繁體中文、English、Français、Deutsch、日本語、한국어、Português、Русский、Español 十种语言之间即时切换并持久化偏好（菜单中保留「跟随系统」，其余语言按**简中、繁中、其他语言按英文首字母排序**排列），完整覆盖主界面、选项弹窗、关于页、手机/本地选择器、操作日志、命令行、安装程序与卸载程序；左右双栏白底列表（支持点击列标题按名称、大小、修改时间、类型排序），路径输入框配备 6 个等大正方形图标按钮（浏览、新建、在资源管理器中打开、返回到、前进到、返回上一级）并提供扁平悬停文字提示；右上角「文件归集选项」（白底蓝框蓝字）与「开始文件归集」按钮严格等大；「关于」页下方信息与软件图标中轴线对齐并提供可点击的 GitHub 仓库超链接；底部左状态栏与右进度条清晰分离。
- **双发行形态（x64 / x86 原生静态编译）**：
  - **安装版（`build/x64/FileGather-Setup-x64.exe` / `build/x86/FileGather-Setup-x86.exe`）**：默认安装路径为 `C:\Program Files\bg2foa-tools\FileGather`；通过「浏览...」按钮自定义目录时自动安装至 `自定义目录\bg2foa-tools\FileGather`，直接在输入框修改路径时按输入内容原样安装不作改变；安装程序与配套卸载程序同步支持十语本地化，默认自动跟随 Windows 系统界面语言且界面无切换按钮。内置版本比对安装判断逻辑（同版本/更高版本自动拦截、运行中提示关闭并安装、自定义路径升级复用原路径）、开始菜单与桌面快捷方式、文件夹右键菜单「使用文件归集器打开为来源目录」以及标准卸载程序（自动清理各语言快捷方式，卸载后若 `bg2foa-tools` 目录已空则自动清理，不影响同目录其他工具）。
  - **单文件免安装版（`build/x64/FileGather-x64.exe` / `build/x86/FileGather-x86.exe`）**：单文件绿色免安装运行，覆盖全部核心 GUI 与 CLI 归集功能，不写入系统安装与右键注册表。
- **图形界面与命令行双模式**：无参数启动进入 GUI，同时提供 `gather` 与 `scan` 命令行子命令（支持 `--lang` 与 `--json` 输出），方便批处理与脚本集成。

---

## 目录结构

```text
FileGather/
├── build.ps1                     # 一键单元测试 + x64/x86 免安装版与安装版编译脚本
├── LICENSE                       # 开源许可证（GNU GPLv3）
├── README.md                     # 简体中文说明文档（默认）
├── README.en.md                  # 英文说明文档
├── README.es.md                  # 西班牙语说明文档
├── README.pt.md                  # 葡萄牙语说明文档
├── README.fr.md                  # 法语说明文档
├── README.de.md                  # 德语说明文档
├── README.ja.md                  # 日语说明文档
├── README.ko.md                  # 朝鲜语说明文档
├── .gitignore                    # Git 忽略规则
├── src/
│   ├── main.cpp                  # 程序入口（GUI / CLI / 安装版钩子）
│   ├── core/                     # 核心归集、目录扫描与手机存储引擎（types / gather / portable_device / i18n_core）
│   ├── gui/                      # 极简扁平化 Win32 GUI（app / dialogs / icons / i18n* / theme）
│   ├── cli/                      # 命令行模块（gather / scan / --lang / --json）
│   ├── shell/                    # 安装版文件夹右键菜单与安装状态检测
│   ├── setup/                    # 自解压 LZMS 安装程序与卸载程序（setup / uninstall / install_path）
│   ├── tools/                    # 安装包载荷打包工具（pack_payload）
│   └── res/                      # 原创黑白蓝图标、清单（Manifest）与版本资源（.rc）
├── tests/
│   └── test_core.cpp             # 核心引擎、安装路径与十语本地化单元测试套件
└── build/                        # 编译产物目录（区分 x64 与 x86 架构）
    ├── x64/                      # 64 位产物（FileGather-x64.exe / FileGather-Setup-x64.exe）
    └── x86/                      # 32 位产物（FileGather-x86.exe / FileGather-Setup-x86.exe）
```

---

## 编译与测试

### 环境要求

- Windows 10 / Windows 11
- **LLVM-MinGW (UCRT)** 工具链（`x86_64-w64-mingw32-clang++.exe` 与 `i686-w64-mingw32-clang++.exe` 及对应 `windres` 与 `llvm-readobj`，可通过 WinGet 安装 `MartinStorsjo.LLVM-MinGW.UCRT`，或设置环境变量 `LLVM_MINGW_BIN`）

### 构建命令

在 PowerShell 中进入源码根目录执行：

```powershell
# 运行完整单元与端到端测试，并构建 x64 / x86 免安装版与安装版至 build\x64\ 与 build\x86\
.\build.ps1

# 跳过测试快速重编全部产物
.\build.ps1 -SkipTests
```

编译完成后在 `build/x64/` 与 `build/x86/` 下生成：
- `FileGather-Setup-x64.exe` / `FileGather-Setup-x86.exe`：自解压安装版
- `FileGather-x64.exe` / `FileGather-x86.exe`：单文件免安装版

---

## 命令行用法（CLI）

免安装版与安装版均支持完整的命令行调用：

```powershell
# 查看版本与帮助
FileGather-x64.exe --version
FileGather-x64.exe --help --lang zh-CN

# 扫描来源目录中匹配的图片文件（JSON 输出）
FileGather-x64.exe scan -s "D:\Photos" -e ".jpg,.png" --json

# 将来源目录及所有子文件夹内的 PDF 与 DOCX 移动归集至目标目录，自动编号重名并清理空子目录
FileGather-x64.exe gather -s "D:\Docs" -t "D:\Collected" -e ".pdf,.docx" --mode move --conflict rename --cleanup-empty

# 复制方式归集，且按扩展名分子目录存放（来源与目标允许相同）
FileGather-x64.exe gather -s "D:\Media" -t "D:\Media" --preset image --mode copy --organize by-ext --json
```

### 常用 CLI 参数

| 参数 | 说明 |
| :--- | :--- |
| `-s, --source <目录>` | 来源文件夹路径（必填） |
| `-t, --target <目录>` | 目标文件夹路径（可与来源相同；`gather` 必填） |
| `-e, --ext <扩展名列表>` | 指定扩展名，如 `.jpg,.png` 或 `*.*` |
| `--preset <类型>` | 预设类别：`image` / `video` / `audio` / `doc` / `archive` / `app` / `code` / `all` |
| `--no-recursive` | 仅扫描当前文件夹，不含子文件夹（默认递归） |
| `--mode <move\|copy>` | 归集方式：`move` 移动（默认）\| `copy` 复制 |
| `--conflict <策略>` | 重名处理：`rename`（默认）\| `skip` \| `overwrite-newer` \| `overwrite` |
| `--organize <结构>` | 存放结构：`flat` 平铺（默认）\| `by-ext` 按扩展名分子目录 |
| `--cleanup-empty` | 移动完成后清理来源子目录中的空文件夹 |
| `--skip-same-size` | 跳过目标目录中已存在同名且同大小的文件 |
| `--lang <locale>` | 输出语言：`zh-CN` / `zh-TW` / `en-US` / `fr-FR` / `de-DE` / `ja-JP` / `ko-KR` / `pt-BR` / `ru-RU` / `es-ES` |
| `-q, --quiet` / `--json` | 简洁输出 / JSON 格式输出 |

---

## 版本管理与发布规范

- **本地版本归档规范**：本地项目按 `version/<版本号>/` 分版本归档管理，每个版本根目录随源码统一保存 `.gitignore`、`LICENSE`、各语言 `README*.md`、`build.ps1` 与本地更新说明 `更新说明.txt`（由 `.gitignore` 忽略，不上传 GitHub），编译产物按架构分别存放在 `build/x64/` 与 `build/x86/`。
- **GitHub 仓库与 Releases 规范**：GitHub 仓库根目录直接存放发布版本的纯净源码与文档（不上传 `version/` 目录、`build/` 产物目录及本地 `更新说明.txt`）；各版本通过纯数字标签（如 `0.1.0`）与 GitHub Releases 发布，Release 标题采用「版本号 - 发布日期」（如 `0.1.0 - 2026-12-22`），文档顶部版本号徽章直接链接至 [GitHub Releases](https://github.com/bg2foa/FileGather/releases)。
- **GitHub 仓库 About 描述（简体中文建议）**：
  > 极简黑白蓝扁平风格的 Windows 文件归集工具，支持按文件类型与自定义扩展名将目录及子目录中的同类文件移动或复制归集至目标目录，提供 GUI 与 CLI，支持十语本地化以及 x64 / x86 安装版与免安装单文件版。

---

## 许可证与免责声明

本项目采用 **GNU General Public License v3.0（GPLv3）** 开源发布，详见 [LICENSE](LICENSE)：

- **允许**：自由使用、复制、修改、分发，包括商业用途。
- **要求**：分发原版或修改后的衍生版本时，必须保留原版权声明与 GPLv3 许可文本，提供对应的完整源代码，且衍生作品同样采用 **GPLv3** 协议开源。

**免责声明**：本软件按“现状（AS-IS）”提供，不附带任何明示或默示的担保。请在正式批量移动重要数据前先在副本目录测试验证，作者不对因误操作或文件移动导致的数据损失承担责任。
