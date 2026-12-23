#include "i18n.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace fg::gui {

namespace {

constexpr const wchar_t* kLangMenuZhCN = L"简体中文, [Chinese (Simplified)]";
constexpr const wchar_t* kLangMenuEnUS = L"English, [English]";
constexpr const wchar_t* kGitHubRepoLabel = L"bg2foa/FileGather";

constexpr LangStrings kZhStrings = {
    ActiveLang::Zh,

    // Brand & Header
    L"FileGather - 文件归集器",
    L"文件归集器",
    L"FileGather",
    L"语言",
    L"关于",
    L"文件归集选项",
    L"开始文件归集",
    L"停止归集",
    L"跟随系统",
    kLangMenuZhCN,
    kLangMenuEnUS,

    // About dialog
    L"关于 文件归集器",
    L"文件归集器",
    L"FileGather",
    L"版本：",
    L"架构：",
    L"作者：@bg2foa",
    L"GitHub仓库：",
    kGitHubRepoLabel,
    L"确定",
    L"安装版",
    L"免安装版",

    // Gather options button & modal dialog
    L"文件归集选项",
    L"归集方式",
    {
        L"移动文件 (剪切)",
        L"复制文件 (保留原文件)",
    },
    {
        L"移动",
        L"复制",
    },
    L"扫描范围",
    {
        L"包含所有子文件夹（递归）",
        L"仅当前文件夹（不含子文件夹）",
    },
    {
        L"递归子文件夹",
        L"仅当前文件夹",
    },
    L"重名处理",
    {
        L"自动编号 (+1)",
        L"跳过已存在文件",
        L"仅覆盖较新文件",
        L"覆盖目标文件",
    },
    L"存放结构",
    {
        L"平铺至目标目录",
        L"按扩展名分子目录",
    },
    L"移动后清理空子目录",
    L"跳过同名同大小文件",

    L"文件类型与扩展名",
    L"（预设类别不支持修改）",
    {
        L"图片图像",
        L"视频文件",
        L"音频文件",
        L"文档办公",
        L"压缩文件",
        L"程序安装包",
        L"代码与配置",
        L"所有文件",
    },
    {
        L"（.jpg, .jpeg, .png, .gif, .bmp, .webp, .svg, .ico, .tif, .tiff, .heic）",
        L"（.mp4, .mkv, .avi, .mov, .wmv, .flv, .webm, .m4v, .ts, .rmvb）",
        L"（.mp3, .wav, .flac, .aac, .ogg, .wma, .m4a, .opus）",
        L"（.pdf, .doc, .docx, .xls, .xlsx, .ppt, .pptx, .txt, .md, .csv, .rtf）",
        L"（.zip, .rar, .7z, .tar, .gz, .bz2, .xz, .cab, .iso）",
        L"（.exe, .msi, .msix, .appx）",
        L"（.c, .cpp, .h, .py, .java, .js, .html, .css, .json, .xml, .yml, .ini）",
        L"（*.*）",
    },

    L"其他",
    L"输入\".扩展名\"，用英文逗号隔开",
    L"仅允许输入英文字母、数字、小数点(.)和英文逗号(,)。",
    L"已勾选「其他」，请在输入框中填写扩展名。",
    L"扩展名格式无效，请按「.jpg, .png」格式用英文逗号隔开。",
    L"请至少勾选一项文件类型，或勾选「其他」并输入扩展名。",
    L"未选择类型",

    // Upper toolbar icon tooltips
    L"扫描来源目录中的匹配文件",
    L"切换：仅在左栏显示匹配当前规则的文件",
    L"提取左栏选中文件的扩展名并添加至自定义扩展名",
    L"互换左侧来源文件夹与右侧目标文件夹",
    L"将目标文件夹设为与来源文件夹相同",
    L"在目标文件夹中新建子文件夹",
    L"在 Windows 资源管理器中打开目标文件夹",
    L"导出本次文件归集结果日志 (.txt)",
    L"清空路径、筛选状态与进度",
    L"打开文件归集选项（设置归集方式、扫描范围、文件类型与扩展名）",

    // Dual panes & middle vertical rail
    L"来源文件夹",
    L"目标文件夹",
    L"手机存储",
    L"浏览文件夹",
    L"新建文件夹",
    L"在 Windows 资源管理器中打开当前文件夹",
    L"返回到",
    L"前进到",
    L"返回上一级",
    L"刷新当前目录列表",
    L"将左栏选中文件夹设为目标目录 (→)",
    L"将右栏选中文件夹设为来源目录 (←)",
    L"将目标目录设为与来源目录相同 (=)",
    L"同时刷新左右双栏目录",

    // Portable phone storage menu & picker
    L"已连接的手机存储（点击切换）",
    L"未检测到已连接的手机（请连接 USB 并选择「传输文件」模式）",
    L"可移动磁盘（U 盘 / SD 卡）",
    L"返回本地文件夹",
    L"刷新已连接设备",
    L"选择文件夹（本地 / 手机存储）",
    L"本地电脑",
    L"手机存储",
    L"浏览本地文件夹...",
    L"请选择手机或手机存储目录（双击进入，点击确定选中）：",
    L"当前未检测到已连接的手机。\r\n\r\n请通过 USB 数据线连接手机，解锁手机屏幕，并在通知栏将 USB 用途设置为「传输文件 / MTP」。\r\n如手机处于 U 盘模式，将在可移动磁盘列表中显示。",
    L"无法访问手机存储，请确认手机已解锁、USB 模式为「传输文件 / MTP」，并已允许访问手机数据。",
    L"正在读取手机存储目录，请稍候...",
    L"已检测到手机：",
    L"手机设备已断开连接，已返回本地目录。",
    L"已切换至手机存储：",
    L"已在手机存储中创建新文件夹：",
    L"请先进入具体手机存储空间（如「内部共享存储空间」），再新建文件夹。",
    L"手机设备",
    L"手机存储",
    L"已连接设备",
    L"请在 Windows 资源管理器中打开手机目录",

    // ListView columns & item type labels
    L"名称",
    L"大小",
    L"修改时间",
    L"类型",
    L"[..] 返回上级目录",
    L"上级目录",
    L"文件夹",
    L" 文件",
    L"文件",
    L"匹配预览",

    // Dialog titles
    L"选择来源文件夹",
    L"选择目标文件夹",
    L"新建文件夹",
    L"请输入新文件夹名称：",
    L"导出归集日志",
    L"暂无可导出的归集记录，请先执行一次文件归集。",
    L"文件归集器 (FileGather) 操作日志",
    L"生成时间: ",
    L"来源目录: ",
    L"目标目录: ",
    L"归集方式: ",
    L"扫描范围: ",
    L"存放结构: ",
    L"结果统计: ",
    L"移动 ",
    L"，复制 ",
    L"，跳过(重名/已在目标) ",
    L"，清理空目录 ",
    L"，失败 ",
    L"，总数据量 ",
    L"已移动",
    L"已复制",
    L"已跳过",
    L"失败",

    // Status & messages
    L"就绪。请设置来源与目标文件夹，可在右上角「文件归集选项」中配置规则，点击「开始文件归集」执行。",
    L"正在扫描匹配文件，请稍候...",
    L"操作已取消。",
    L"请先选择或输入有效的来源文件夹。",
    L"请先选择或输入目标文件夹。",
    L"所选来源文件夹不存在，请检查路径。",
    L"无法创建目标文件夹，请检查路径与权限。",
    L"文件类型或扩展名配置无效，请点击「文件归集选项」检查设置。",
    L"在来源目录中未找到符合当前规则的匹配文件。",
    L"请先在左侧列表中选中一个文件以提取其扩展名。",
    L"已将目标文件夹设为与来源文件夹相同。",
    L"已互换来源文件夹与目标文件夹。",
    L"已将左栏选中文件夹设为目标文件夹。",
    L"已将右栏选中文件夹设为来源文件夹。",
    L"目录已刷新。",
    L"已创建新文件夹：",
    L"创建文件夹失败，请检查名称是否合法或已存在。",
    L"目标文件夹不存在，无法在资源管理器中打开。",
    L"归集日志已保存至：",
    L"保存日志失败，请检查文件路径与写入权限。",
    L"左栏已切换为「仅显示匹配文件」预览视图。",
    L"左栏已切换为「目录浏览」视图。",
    L"已将扩展名添加至「其他」：",
    L"已清空路径与状态。",
    L"文件归集选项已更新。",
    L"符合条件的文件均已位于目标目录，无需移动。",
    L"正在停止归集，请稍候...",
    L"正在准备移动归集...",
    L"正在准备复制归集...",
    L"操作失败，请检查参数与权限。",
    L"文件读写失败，请检查权限或磁盘空间。",

    // Dynamic formatting fragments
    L"扫描完成：共匹配 ",
    L" 个文件（总大小 ",
    L"）。",
    L"（其中 ",
    L" 个已在目标目录）",
    L" 个文件 (",
    L" 已跳过 ",
    L" 个；",
    L" 已清理空目录 ",
    L" 个；",
    L" 失败 ",
    L" 个！",
    L"共 ",
    L" 项",
    L" · 匹配 ",
    L" 个",
    L" · 上次归集 +",
    L"（路径不存在）",
    L"确定要停止当前正在进行的文件归集操作吗？",
    L"提示",
    L"错误",
    L"归集完成",
    L"提示",
    L"确定",
    L"取消",
};

constexpr LangStrings kEnStrings = {
    ActiveLang::En,

    // Brand & Header
    L"FileGather - File Gatherer",
    L"FileGather",
    L"File Gatherer",
    L"Language",
    L"About",
    L"Options",
    L"Start Gather",
    L"Stop Gather",
    L"Follow System",
    kLangMenuZhCN,
    kLangMenuEnUS,

    // About dialog
    L"About FileGather",
    L"FileGather",
    L"File Gatherer",
    L"Version: ",
    L"Arch: ",
    L"Author: @bg2foa",
    L"GitHub Repo: ",
    kGitHubRepoLabel,
    L"OK",
    L"Installed",
    L"Portable",

    // Gather options button & modal dialog
    L"Gather Options",
    L"Action",
    {
        L"Move Files (Cut)",
        L"Copy Files (Keep Originals)",
    },
    {
        L"Move",
        L"Copy",
    },
    L"Scope",
    {
        L"Include Subfolders (Recursive)",
        L"Current Folder Only (No Subfolders)",
    },
    {
        L"Recursive",
        L"Current Only",
    },
    L"Duplicates",
    {
        L"Auto-Rename (+1)",
        L"Skip Existing Files",
        L"Overwrite if Newer",
        L"Overwrite Existing",
    },
    L"Layout",
    {
        L"Flat in Target Folder",
        L"Subfolders by Extension",
    },
    L"Clean empty subfolders",
    L"Skip same name and size",

    L"File Types and Extensions",
    L"(Presets are fixed)",
    {
        L"Images",
        L"Videos",
        L"Audio",
        L"Documents",
        L"Archives",
        L"Installers",
        L"Code and Config",
        L"All Files",
    },
    {
        L"(.jpg, .jpeg, .png, .gif, .bmp, .webp, .svg, .ico, .tif, .tiff, .heic)",
        L"(.mp4, .mkv, .avi, .mov, .wmv, .flv, .webm, .m4v, .ts, .rmvb)",
        L"(.mp3, .wav, .flac, .aac, .ogg, .wma, .m4a, .opus)",
        L"(.pdf, .doc, .docx, .xls, .xlsx, .ppt, .pptx, .txt, .md, .csv, .rtf)",
        L"(.zip, .rar, .7z, .tar, .gz, .bz2, .xz, .cab, .iso)",
        L"(.exe, .msi, .msix, .appx)",
        L"(.c, .cpp, .h, .py, .java, .js, .html, .css, .json, .xml, .yml, .ini)",
        L"(*.*)",
    },

    L"Other",
    L"e.g. .jpg, .png (comma-separated)",
    L"Only letters, digits, dots (.), and commas (,) are allowed.",
    L"\"Other\" is checked; please enter at least one extension.",
    L"Invalid extension format. Use \".ext\" separated by commas (e.g. .jpg, .png).",
    L"Please select at least one file type or specify an extension under \"Other\".",
    L"No type selected",

    // Upper toolbar icon tooltips
    L"Scan matching files in source folder",
    L"Toggle: show only matching files in left pane",
    L"Add selected file extension to custom extensions",
    L"Swap source and target folders",
    L"Set target folder same as source folder",
    L"Create new subfolder in target folder",
    L"Open target folder in Windows Explorer",
    L"Export gather operation log (.txt)",
    L"Clear paths, filters, and progress",
    L"Open Gather Options (action, scope, file types and extensions)",

    // Dual panes & middle vertical rail
    L"Source Folder",
    L"Target Folder",
    L"Phone Storage",
    L"Browse Folder",
    L"New Folder",
    L"Open Current Folder in Windows Explorer",
    L"Back",
    L"Forward",
    L"Up One Level",
    L"Refresh current folder list",
    L"Set selected left folder as target (→)",
    L"Set selected right folder as source (←)",
    L"Set target folder same as source (=)",
    L"Refresh both panes",

    // Portable phone storage menu & picker
    L"Connected Phone Storage (click to open)",
    L"No phone detected (connect via USB and choose File Transfer mode)",
    L"Removable Drives (USB / SD)",
    L"Back to Local Folder",
    L"Refresh Connected Devices",
    L"Select Folder (Local / Phone Storage)",
    L"Local PC",
    L"Phone Storage",
    L"Browse Local Folder...",
    L"Select a phone or phone storage folder (double-click to open, click OK to select):",
    L"No connected phone was detected.\r\n\r\nPlease connect your phone via USB, unlock the screen, and choose File Transfer (MTP) in USB settings.\r\nPhones in USB Mass Storage mode will appear under removable drives.",
    L"Cannot access phone storage. Please make sure the phone is unlocked, set to File Transfer (MTP), and data access is allowed.",
    L"Reading phone storage directory, please wait...",
    L"Detected phone: ",
    L"Phone disconnected; returned to local folder.",
    L"Switched to phone storage: ",
    L"Created new folder in phone storage: ",
    L"Please open a phone storage volume (such as Internal shared storage) before creating a new folder.",
    L"Phone Device",
    L"Phone Storage",
    L"Connected Devices",
    L"Open phone storage in Windows Explorer",

    // ListView columns & item type labels
    L"Name",
    L"Size",
    L"Date Modified",
    L"Type",
    L"[..] Parent Folder",
    L"Parent",
    L"Folder",
    L" File",
    L"File",
    L"Matched Preview",

    // Dialog titles
    L"Select Source Folder",
    L"Select Target Folder",
    L"New Folder",
    L"Enter new folder name:",
    L"Export Gather Log",
    L"No gather record to export yet. Please run a gather operation first.",
    L"FileGather Operation Log",
    L"Timestamp: ",
    L"Source Folder: ",
    L"Target Folder: ",
    L"Action: ",
    L"Scope: ",
    L"Layout: ",
    L"Summary: ",
    L"Moved ",
    L", Copied ",
    L", Skipped ",
    L", Cleaned folders ",
    L", Failed ",
    L", Total size ",
    L"Moved",
    L"Copied",
    L"Skipped",
    L"Failed",

    // Status & messages
    L"Ready. Set source and target folders, configure rules in Options, then click Start Gather.",
    L"Scanning for matching files, please wait...",
    L"Operation cancelled.",
    L"Please select or enter a valid source folder first.",
    L"Please select or enter a target folder first.",
    L"The selected source folder does not exist. Please check the path.",
    L"Failed to create target folder. Please check the path and permissions.",
    L"Invalid file type or extension settings. Please check Gather Options.",
    L"No matching files found in the source folder.",
    L"Please select a file in the left pane first to extract its extension.",
    L"Target folder set to be the same as source folder.",
    L"Swapped source and target folders.",
    L"Set selected left folder as target folder.",
    L"Set selected right folder as source folder.",
    L"Folders refreshed.",
    L"Created new folder: ",
    L"Failed to create folder. Check whether the name is valid or already exists.",
    L"Target folder does not exist and cannot be opened in Explorer.",
    L"Gather log saved to: ",
    L"Failed to save log. Please check the path and write permissions.",
    L"Left pane switched to Matched Files Preview.",
    L"Left pane switched to Folder Browse view.",
    L"Added extension to \"Other\": ",
    L"Cleared paths and status.",
    L"Gather options updated.",
    L"All matching files are already in the target folder; nothing to move.",
    L"Stopping gather operation, please wait...",
    L"Preparing to move files...",
    L"Preparing to copy files...",
    L"Operation failed. Please check parameters and permissions.",
    L"File I/O error. Please check permissions or disk space.",

    // Dynamic formatting fragments
    L"Scan complete: matched ",
    L" file(s) (total size ",
    L").",
    L" (",
    L" already in target)",
    L" file(s) (",
    L" Skipped ",
    L";",
    L" Cleaned dirs ",
    L";",
    L" Failed ",
    L"!",
    L"",
    L" item(s)",
    L" · Matched ",
    L"",
    L" · Last gather +",
    L"(Path not found)",
    L"Stop the current file gather operation?",
    L"Warning",
    L"Error",
    L"Gather Complete",
    L"Information",
    L"OK",
    L"Cancel",
};

constexpr const wchar_t* kRegPrefsKey = L"Software\\FileGather";
constexpr const wchar_t* kRegLangVal  = L"Language";

} // namespace

LangMode load_lang_mode() {
    // 默认简体中文（未保存用户偏好时）
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegPrefsKey, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        wchar_t buf[32]{};
        DWORD sz = sizeof(buf);
        DWORD type = 0;
        if (RegQueryValueExW(hKey, kRegLangVal, nullptr, &type,
                             reinterpret_cast<LPBYTE>(buf), &sz) == ERROR_SUCCESS &&
            type == REG_SZ) {
            RegCloseKey(hKey);
            if (_wcsicmp(buf, L"en-US") == 0 || _wcsicmp(buf, L"en") == 0) {
                return LangMode::EnUS;
            }
            if (_wcsicmp(buf, L"system") == 0) {
                return LangMode::System;
            }
            return LangMode::ZhCN;
        }
        RegCloseKey(hKey);
    }
    return LangMode::ZhCN;
}

void save_lang_mode(LangMode mode) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegPrefsKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
                        KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return;
    }
    const wchar_t* val = L"zh-CN";
    if (mode == LangMode::EnUS) val = L"en-US";
    else if (mode == LangMode::System) val = L"system";
    RegSetValueExW(hKey, kRegLangVal, 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(val),
                   static_cast<DWORD>((std::wcslen(val) + 1) * sizeof(wchar_t)));
    RegCloseKey(hKey);
}

ActiveLang resolve_lang(LangMode mode) {
    if (mode == LangMode::ZhCN) return ActiveLang::Zh;
    if (mode == LangMode::EnUS) return ActiveLang::En;
    LANGID lid = GetUserDefaultUILanguage();
    return (PRIMARYLANGID(lid) == LANG_CHINESE) ? ActiveLang::Zh : ActiveLang::En;
}

const LangStrings& get_strings(ActiveLang lang) {
    return lang == ActiveLang::En ? kEnStrings : kZhStrings;
}

} // namespace fg::gui
