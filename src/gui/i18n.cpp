#include "i18n.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cwctype>

namespace fg::gui {

namespace {

constexpr const wchar_t* kLangMenuZhCN = L"简体中文, [Chinese (Simplified)]";
constexpr const wchar_t* kLangMenuZhTW = L"繁體中文, [Chinese (Traditional)]";
constexpr const wchar_t* kLangMenuEnUS = L"English, [English]";
constexpr const wchar_t* kLangMenuRuRU = L"Русский, [Russian]";
constexpr const wchar_t* kGitHubRepoLabel = L"bg2foa/FileGather";

bool is_ascii_upper(char c) { return c >= 'A' && c <= 'Z'; }
char to_ascii_lower(char c) { return is_ascii_upper(c) ? static_cast<char>(c - 'A' + 'a') : c; }

constexpr LangStrings kZhCNStrings = {
    ActiveLang::ZhCN,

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
    kLangMenuZhTW,
    kLangMenuEnUS,
    kLangMenuRuRU,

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
    L" 等",
    L"项",
    L"等",
    L"类",
    L" + ",
    L"项扩展名",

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
    L"浏览手机目录...",
    L"刷新已连接设备",
    L"[手机] ",
    L"[磁盘] ",
    L"选择文件夹（本地 / 手机存储）",
    L"本地电脑",
    L"手机存储",
    L"浏览本地文件夹...",
    L"本地磁盘 (",
    L"磁盘",
    L"可移动磁盘",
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
    L"文本日志文件 (*.txt)\0*.txt\0所有文件 (*.*)\0*.*\0",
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

constexpr LangStrings kZhTWStrings = {
    ActiveLang::ZhTW,

    // Brand & Header
    L"FileGather - 檔案歸集器",
    L"檔案歸集器",
    L"FileGather",
    L"語言",
    L"關於",
    L"檔案歸集選項",
    L"開始檔案歸集",
    L"停止歸集",
    L"跟隨系統",
    kLangMenuZhCN,
    kLangMenuZhTW,
    kLangMenuEnUS,
    kLangMenuRuRU,

    // About dialog
    L"關於 檔案歸集器",
    L"檔案歸集器",
    L"FileGather",
    L"版本：",
    L"架構：",
    L"作者：@bg2foa",
    L"GitHub儲存庫：",
    kGitHubRepoLabel,
    L"確定",
    L"安裝版",
    L"可攜版",

    // Gather options button & modal dialog
    L"檔案歸集選項",
    L"歸集方式",
    {
        L"移動檔案 (剪下)",
        L"複製檔案 (保留原檔)",
    },
    {
        L"移動",
        L"複製",
    },
    L"掃描範圍",
    {
        L"包含所有子資料夾（遞迴）",
        L"僅目前資料夾（不含子資料夾）",
    },
    {
        L"遞迴子資料夾",
        L"僅目前資料夾",
    },
    L"重名處理",
    {
        L"自動編號 (+1)",
        L"跳過已存在檔案",
        L"僅覆蓋較新檔案",
        L"覆蓋目標檔案",
    },
    L"存放結構",
    {
        L"平鋪至目標目錄",
        L"按副檔名分子目錄",
    },
    L"移動後清理空子目錄",
    L"跳過同名同大小檔案",

    L"檔案類型與副檔名",
    L"（預設類別不支援修改）",
    {
        L"圖片影像",
        L"影片檔案",
        L"音訊檔案",
        L"文件辦公",
        L"壓縮檔案",
        L"安裝程式",
        L"程式碼與設定",
        L"所有檔案",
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
    L"輸入\".副檔名\"，以半形逗號隔開",
    L"僅允許輸入英文字母、數字、小數點(.)與半形逗號(,)。",
    L"已勾選「其他」，請在輸入框中填寫副檔名。",
    L"副檔名格式無效，請以「.jpg, .png」格式用半形逗號隔開。",
    L"請至少勾選一項檔案類型，或勾選「其他」並輸入副檔名。",
    L"未選擇類型",
    L" 等",
    L"項",
    L"等",
    L"類",
    L" + ",
    L"項副檔名",

    // Upper toolbar icon tooltips
    L"掃描來源目錄中符合的檔案",
    L"切換：僅在左欄顯示符合目前規則的檔案",
    L"擷取左欄選取檔案的副檔名並加入自訂副檔名",
    L"互換左側來源資料夾與右側目標資料夾",
    L"將目標資料夾設為與來源資料夾相同",
    L"在目標資料夾中建立子資料夾",
    L"在 Windows 檔案總管中開啟目標資料夾",
    L"匯出本次檔案歸集結果日誌 (.txt)",
    L"清除路徑、篩選狀態與進度",
    L"開啟檔案歸集選項（設定歸集方式、掃描範圍、檔案類型與副檔名）",

    // Dual panes & middle vertical rail
    L"來源資料夾",
    L"目標資料夾",
    L"手機儲存空間",
    L"瀏覽資料夾",
    L"新增資料夾",
    L"在 Windows 檔案總管中開啟目前資料夾",
    L"返回",
    L"前進",
    L"上一層",
    L"重新整理目前目錄清單",
    L"將左欄選取資料夾設為目標目錄 (→)",
    L"將右欄選取資料夾設為來源目錄 (←)",
    L"將目標目錄設為與來源目錄相同 (=)",
    L"同時重新整理左右雙欄目錄",

    // Portable phone storage menu & picker
    L"已連接的手機儲存空間（點擊切換）",
    L"未偵測到已連接的手機（請連接 USB 並選擇「傳輸檔案」模式）",
    L"卸除式磁碟（USB 隨身碟 / SD 卡）",
    L"返回本機資料夾",
    L"瀏覽手機目錄...",
    L"重新整理已連接裝置",
    L"[手機] ",
    L"[磁碟] ",
    L"選擇資料夾（本機 / 手機儲存空間）",
    L"本機電腦",
    L"手機儲存空間",
    L"瀏覽本機資料夾...",
    L"本機磁碟 (",
    L"磁碟",
    L"卸除式磁碟",
    L"請選擇手機或手機儲存空間目錄（按兩下進入，點擊確定選取）：",
    L"目前未偵測到已連接的手機。\r\n\r\n請透過 USB 傳輸線連接手機，解除鎖定螢幕，並在通知欄將 USB 用途設為「傳輸檔案 / MTP」。\r\n若手機處於大量儲存模式，將顯示於卸除式磁碟清單中。",
    L"無法存取手機儲存空間，請確認手機已解鎖、USB 模式為「傳輸檔案 / MTP」，並已允許存取手機資料。",
    L"正在讀取手機儲存空間目錄，請稍候...",
    L"已偵測到手機：",
    L"手機裝置已中斷連線，已返回本機目錄。",
    L"已切換至手機儲存空間：",
    L"已在手機儲存空間中建立新資料夾：",
    L"請先進入具體手機儲存空間（例如「內部共用儲存空間」），再建立新資料夾。",
    L"手機裝置",
    L"手機儲存空間",
    L"已連接裝置",
    L"請在 Windows 檔案總管中開啟手機目錄",

    // ListView columns & item type labels
    L"名稱",
    L"大小",
    L"修改日期",
    L"類型",
    L"[..] 返回上一層目錄",
    L"上一層目錄",
    L"資料夾",
    L" 檔案",
    L"檔案",
    L"符合預覽",

    // Dialog titles
    L"選擇來源資料夾",
    L"選擇目標資料夾",
    L"新增資料夾",
    L"請輸入新資料夾名稱：",
    L"匯出歸集日誌",
    L"文字日誌檔案 (*.txt)\0*.txt\0所有檔案 (*.*)\0*.*\0",
    L"暫無可匯出的歸集記錄，請先執行一次檔案歸集。",
    L"檔案歸集器 (FileGather) 操作日誌",
    L"產生時間: ",
    L"來源目錄: ",
    L"目標目錄: ",
    L"歸集方式: ",
    L"掃描範圍: ",
    L"存放結構: ",
    L"結果統計: ",
    L"移動 ",
    L"，複製 ",
    L"，跳過(重名/已在目標) ",
    L"，清理空目錄 ",
    L"，失敗 ",
    L"，總資料量 ",
    L"已移動",
    L"已複製",
    L"已跳過",
    L"失敗",

    // Status & messages
    L"就緒。請設定來源與目標資料夾，可在右上角「檔案歸集選項」中設定規則，點擊「開始檔案歸集」執行。",
    L"正在掃描符合的檔案，請稍候...",
    L"操作已取消。",
    L"請先選擇或輸入有效的來源資料夾。",
    L"請先選擇或輸入目標資料夾。",
    L"所選來源資料夾不存在，請檢查路徑。",
    L"無法建立目標資料夾，請檢查路徑與權限。",
    L"檔案類型或副檔名設定無效，請點擊「檔案歸集選項」檢查設定。",
    L"在來源目錄中找不到符合目前規則的檔案。",
    L"請先在左側清單中選取一個檔案以擷取副檔名。",
    L"已將目標資料夾設為與來源資料夾相同。",
    L"已互換來源資料夾與目標資料夾。",
    L"已將左欄選取資料夾設為目標資料夾。",
    L"已將右欄選取資料夾設為來源資料夾。",
    L"目錄已重新整理。",
    L"已建立新資料夾：",
    L"建立資料夾失敗，請檢查名稱是否合法或已存在。",
    L"目標資料夾不存在，無法在檔案總管中開啟。",
    L"歸集日誌已儲存至：",
    L"儲存日誌失敗，請檢查檔案路徑與寫入權限。",
    L"左欄已切換為「僅顯示符合檔案」預覽檢視。",
    L"左欄已切換為「目錄瀏覽」檢視。",
    L"已將副檔名加入「其他」：",
    L"已清除路徑與狀態。",
    L"檔案歸集選項已更新。",
    L"符合條件的檔案均已位於目標目錄，無需移動。",
    L"正在停止歸集，請稍候...",
    L"正在準備移動歸集...",
    L"正在準備複製歸集...",
    L"操作失敗，請檢查參數與權限。",
    L"檔案讀寫失敗，請檢查權限或磁碟空間。",

    // Dynamic formatting fragments
    L"掃描完成：共符合 ",
    L" 個檔案（總大小 ",
    L"）。",
    L"（其中 ",
    L" 個已在目標目錄）",
    L" 個檔案 (",
    L" 已跳過 ",
    L" 個；",
    L" 已清理空目錄 ",
    L" 個；",
    L" 失敗 ",
    L" 個！",
    L"共 ",
    L" 項",
    L" · 符合 ",
    L" 個",
    L" · 上次歸集 +",
    L"（路徑不存在）",
    L"確定要停止目前進行中的檔案歸集操作嗎？",
    L"提示",
    L"錯誤",
    L"歸集完成",
    L"提示",
    L"確定",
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
    kLangMenuZhTW,
    kLangMenuEnUS,
    kLangMenuRuRU,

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
    L" (+",
    L")",
    L" (+",
    L")",
    L" + ",
    L" ext",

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
    L"Browse Phone Folders...",
    L"Refresh Connected Devices",
    L"[Phone] ",
    L"[Drive] ",
    L"Select Folder (Local / Phone Storage)",
    L"Local PC",
    L"Phone Storage",
    L"Browse Local Folder...",
    L"Local Disk (",
    L"Drive",
    L"Removable Drive",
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
    L"Text Log Files (*.txt)\0*.txt\0All Files (*.*)\0*.*\0",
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

constexpr LangStrings kRuStrings = {
    ActiveLang::Ru,

    // Brand & Header
    L"FileGather — Сборщик файлов",
    L"FileGather",
    L"Сборщик файлов",
    L"Язык",
    L"О программе",
    L"Параметры",
    L"Начать сбор",
    L"Стоп",
    L"Как в системе",
    kLangMenuZhCN,
    kLangMenuZhTW,
    kLangMenuEnUS,
    kLangMenuRuRU,

    // About dialog
    L"О программе FileGather",
    L"FileGather",
    L"Сборщик файлов",
    L"Версия: ",
    L"Архитектура: ",
    L"Автор: @bg2foa",
    L"Репозиторий GitHub: ",
    kGitHubRepoLabel,
    L"OK",
    L"Установленная",
    L"Портативная",

    // Gather options button & modal dialog
    L"Параметры сбора файлов",
    L"Действие",
    {
        L"Переместить (вырезать)",
        L"Копировать (сохранить оригиналы)",
    },
    {
        L"Переместить",
        L"Копировать",
    },
    L"Область",
    {
        L"Включая все подпапки (рекурсивно)",
        L"Только текущая папка (без подпапок)",
    },
    {
        L"С подпапками",
        L"Текущая папка",
    },
    L"При совпадении",
    {
        L"Автонумерация (+1)",
        L"Пропускать существующие",
        L"Заменять более новые",
        L"Перезаписывать существующие",
    },
    L"Структура",
    {
        L"Плоско в целевую папку",
        L"По подпапкам расширений",
    },
    L"Удалять пустые подпапки",
    L"Пропускать одинаковые",

    L"Типы и расширения файлов",
    L"(предустановки фиксированы)",
    {
        L"Изображения",
        L"Видео",
        L"Аудио",
        L"Документы",
        L"Архивы",
        L"Установщики",
        L"Код и конфиги",
        L"Все файлы",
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

    L"Другие",
    L"напр. .jpg, .png (через запятую)",
    L"Допустимы только латинские буквы, цифры, точка (.) и запятая (,).",
    L"Отмечено «Другие»; укажите хотя бы одно расширение.",
    L"Неверный формат расширения. Вводите через запятую (напр. .jpg, .png).",
    L"Выберите хотя бы один тип файлов или укажите расширение в «Другие».",
    L"Тип не выбран",
    L" (ещё ",
    L")",
    L" (+",
    L")",
    L" + ",
    L" расш.",

    // Upper toolbar icon tooltips
    L"Сканировать подходящие файлы в исходной папке",
    L"Переключить: показывать только подходящие файлы слева",
    L"Добавить расширение выбранного файла в пользовательские",
    L"Поменять местами исходную и целевую папки",
    L"Сделать целевую папку совпадающей с исходной",
    L"Создать подпапку в целевой папке",
    L"Открыть целевую папку в Проводнике Windows",
    L"Экспортировать журнал текущего сбора (.txt)",
    L"Очистить пути, фильтры и прогресс",
    L"Открыть параметры сбора (действие, область, типы и расширения)",

    // Dual panes & middle vertical rail
    L"Исходная папка",
    L"Целевая папка",
    L"Телефон",
    L"Обзор папки",
    L"Новая папка",
    L"Открыть текущую папку в Проводнике Windows",
    L"Назад",
    L"Вперёд",
    L"На уровень выше",
    L"Обновить список текущей папки",
    L"Назначить выбранную слева папку целевой (→)",
    L"Назначить выбранную справа папку исходной (←)",
    L"Указать целевую папку равной исходной (=)",
    L"Обновить обе панели",

    // Portable phone storage menu & picker
    L"Подключённая память телефона (нажмите для выбора)",
    L"Телефон не обнаружен (подключите по USB в режиме передачи файлов)",
    L"Съёмные диски (USB / SD)",
    L"Вернуться в локальную папку",
    L"Обзор папок телефона...",
    L"Обновить подключённые устройства",
    L"[Тел.] ",
    L"[Диск] ",
    L"Выбор папки (Компьютер / Телефон)",
    L"Этот компьютер",
    L"Телефон",
    L"Выбрать локальную папку...",
    L"Локальный диск (",
    L"Диск",
    L"Съёмный диск",
    L"Выберите телефон или папку памяти телефона (дважды нажмите для входа, затем OK):",
    L"Подключённый телефон не обнаружен.\r\n\r\nПодключите телефон по USB, разблокируйте экран и выберите режим «Передача файлов / MTP».\r\nТелефоны в режиме USB-накопителя отображаются в списке съёмных дисков.",
    L"Нет доступа к памяти телефона. Убедитесь, что телефон разблокирован, выбран режим MTP и разрешён доступ к данным.",
    L"Чтение каталога памяти телефона, подождите...",
    L"Обнаружен телефон: ",
    L"Телефон отключён; выполнен возврат в локальную папку.",
    L"Переключено на память телефона: ",
    L"Создана новая папка в памяти телефона: ",
    L"Сначала откройте том памяти телефона (например, внутреннюю память), чтобы создать папку.",
    L"Устройство",
    L"Память телефона",
    L"Подключённые устройства",
    L"Открыть память телефона в Проводнике Windows",

    // ListView columns & item type labels
    L"Имя",
    L"Размер",
    L"Дата изменения",
    L"Тип",
    L"[..] На уровень выше",
    L"Родительская",
    L"Папка",
    L" файл",
    L"Файл",
    L"Совпадения",

    // Dialog titles
    L"Выбор исходной папки",
    L"Выбор целевой папки",
    L"Новая папка",
    L"Введите имя новой папки:",
    L"Экспорт журнала сбора",
    L"Текстовые файлы журнала (*.txt)\0*.txt\0Все файлы (*.*)\0*.*\0",
    L"Пока нет записей для экспорта. Сначала выполните сбор файлов.",
    L"Журнал операций FileGather",
    L"Время: ",
    L"Исходная папка: ",
    L"Целевая папка: ",
    L"Действие: ",
    L"Область: ",
    L"Структура: ",
    L"Итоги: ",
    L"Перемещено: ",
    L", скопировано: ",
    L", пропущено: ",
    L", очищено папок: ",
    L", ошибок: ",
    L", объём: ",
    L"Перемещено",
    L"Скопировано",
    L"Пропущено",
    L"Ошибка",

    // Status & messages
    L"Готово. Укажите исходную и целевую папки, настройте правила в «Параметры» и нажмите «Начать сбор».",
    L"Поиск подходящих файлов, подождите...",
    L"Операция отменена.",
    L"Сначала выберите или введите корректную исходную папку.",
    L"Сначала выберите или введите целевую папку.",
    L"Выбранная исходная папка не существует. Проверьте путь.",
    L"Не удалось создать целевую папку. Проверьте путь и права доступа.",
    L"Неверные настройки типов или расширений. Проверьте «Параметры».",
    L"В исходной папке не найдено подходящих файлов.",
    L"Сначала выберите файл в левой панели, чтобы извлечь его расширение.",
    L"Целевая папка установлена равной исходной.",
    L"Исходная и целевая папки поменяны местами.",
    L"Выбранная папка слева назначена целевой.",
    L"Выбранная папка справа назначена исходной.",
    L"Содержимое папок обновлено.",
    L"Создана новая папка: ",
    L"Не удалось создать папку. Проверьте имя и убедитесь, что она не существует.",
    L"Целевая папка не существует и не может быть открыта в Проводнике.",
    L"Журнал сбора сохранён: ",
    L"Не удалось сохранить журнал. Проверьте путь и права на запись.",
    L"Левая панель переключена в предпросмотр совпадений.",
    L"Левая панель переключена в режим обзора папок.",
    L"Добавлено расширение в «Другие»: ",
    L"Пути и состояние сброшены.",
    L"Параметры сбора обновлены.",
    L"Все подходящие файлы уже находятся в целевой папке; перемещение не требуется.",
    L"Остановка сбора файлов, подождите...",
    L"Подготовка к перемещению файлов...",
    L"Подготовка к копированию файлов...",
    L"Операция не выполнена. Проверьте параметры и права доступа.",
    L"Ошибка ввода-вывода. Проверьте права доступа и свободное место на диске.",

    // Dynamic formatting fragments
    L"Сканирование завершено: найдено ",
    L" файл(а) (объём ",
    L").",
    L" (",
    L" уже в целевой папке)",
    L" файл(а) (",
    L" Пропущено ",
    L";",
    L" Очищено папок ",
    L";",
    L" Ошибок ",
    L"!",
    L"",
    L" объект(ов)",
    L" · Совпало ",
    L"",
    L" · Последний сбор +",
    L"(Путь не найден)",
    L"Остановить текущую операцию сбора файлов?",
    L"Предупреждение",
    L"Ошибка",
    L"Сбор завершён",
    L"Информация",
    L"OK",
    L"Отмена",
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
            if (_wcsicmp(buf, L"zh-TW") == 0 || _wcsicmp(buf, L"zh-HK") == 0 ||
                _wcsicmp(buf, L"zh-MO") == 0 || _wcsicmp(buf, L"zh-Hant") == 0) {
                return LangMode::ZhTW;
            }
            if (_wcsicmp(buf, L"en-US") == 0 || _wcsicmp(buf, L"en") == 0) {
                return LangMode::EnUS;
            }
            if (_wcsicmp(buf, L"ru-RU") == 0 || _wcsicmp(buf, L"ru") == 0) {
                return LangMode::RuRU;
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
    if (mode == LangMode::ZhTW) val = L"zh-TW";
    else if (mode == LangMode::EnUS) val = L"en-US";
    else if (mode == LangMode::RuRU) val = L"ru-RU";
    else if (mode == LangMode::System) val = L"system";
    RegSetValueExW(hKey, kRegLangVal, 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(val),
                   static_cast<DWORD>((std::wcslen(val) + 1) * sizeof(wchar_t)));
    RegCloseKey(hKey);
}

ActiveLang locale_name_to_lang(const std::wstring& locale_name) {
    if (locale_name.size() >= 2) {
        std::wstring low = locale_name;
        for (auto& ch : low) {
            if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
        }
        if (low.rfind(L"zh", 0) == 0) {
            if (low == L"zh-tw" || low == L"zh-hk" || low == L"zh-mo" ||
                low.rfind(L"zh-hant", 0) == 0) {
                return ActiveLang::ZhTW;
            }
            return ActiveLang::ZhCN;
        }
        if (low == L"ru" || low.rfind(L"ru-", 0) == 0) {
            return ActiveLang::Ru;
        }
        if (low == L"en" || low.rfind(L"en-", 0) == 0) {
            return ActiveLang::En;
        }
    }
    return ActiveLang::En;
}

ActiveLang lang_id_to_active_lang(unsigned short lang_id) {
    WORD prim = PRIMARYLANGID(lang_id);
    WORD sub  = SUBLANGID(lang_id);
    if (prim == LANG_CHINESE) {
        if (sub == SUBLANG_CHINESE_TRADITIONAL || sub == SUBLANG_CHINESE_HONGKONG ||
            sub == SUBLANG_CHINESE_MACAU) {
            return ActiveLang::ZhTW;
        }
        return ActiveLang::ZhCN;
    }
    if (prim == LANG_RUSSIAN) return ActiveLang::Ru;
    return ActiveLang::En;
}

ActiveLang detect_system_lang() {
    wchar_t loc[LOCALE_NAME_MAX_LENGTH]{};
    if (GetUserDefaultLocaleName(loc, LOCALE_NAME_MAX_LENGTH) > 0 && loc[0] != L'\0') {
        std::wstring low = loc;
        for (auto& ch : low) {
            if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
        }
        if (low.rfind(L"zh", 0) == 0 || low == L"ru" || low.rfind(L"ru-", 0) == 0 ||
            low == L"en" || low.rfind(L"en-", 0) == 0) {
            return locale_name_to_lang(low);
        }
    }
    return lang_id_to_active_lang(GetUserDefaultUILanguage());
}

ActiveLang resolve_lang(LangMode mode) {
    if (mode == LangMode::ZhCN) return ActiveLang::ZhCN;
    if (mode == LangMode::ZhTW) return ActiveLang::ZhTW;
    if (mode == LangMode::EnUS) return ActiveLang::En;
    if (mode == LangMode::RuRU) return ActiveLang::Ru;
    return detect_system_lang();
}

const LangStrings& get_strings(ActiveLang lang) {
    switch (lang) {
        case ActiveLang::ZhTW: return kZhTWStrings;
        case ActiveLang::En:   return kEnStrings;
        case ActiveLang::Ru:   return kRuStrings;
        case ActiveLang::ZhCN:
        default:               return kZhCNStrings;
    }
}

std::vector<LangMenuOption> get_ordered_language_options() {
    // 规则：简中第一、繁中第二，其余语言按英文名称首字母升序排列
    std::vector<LangMenuOption> opts = {
        { LangMode::ZhCN, kLangMenuZhCN, "Chinese (Simplified)" },
        { LangMode::ZhTW, kLangMenuZhTW, "Chinese (Traditional)" },
        { LangMode::EnUS, kLangMenuEnUS, "English" },
        { LangMode::RuRU, kLangMenuRuRU, "Russian" },
    };
    std::stable_sort(opts.begin(), opts.end(), [](const LangMenuOption& a, const LangMenuOption& b) {
        auto rank = [](LangMode m) -> int {
            if (m == LangMode::ZhCN) return 0;
            if (m == LangMode::ZhTW) return 1;
            return 2;
        };
        int ra = rank(a.mode);
        int rb = rank(b.mode);
        if (ra != rb) return ra < rb;
        if (ra == 2) {
            const unsigned char* pa = reinterpret_cast<const unsigned char*>(a.en_sort_key);
            const unsigned char* pb = reinterpret_cast<const unsigned char*>(b.en_sort_key);
            while (*pa && *pb) {
                unsigned char ca = static_cast<unsigned char>(to_ascii_lower(static_cast<char>(*pa)));
                unsigned char cb = static_cast<unsigned char>(to_ascii_lower(static_cast<char>(*pb)));
                if (ca != cb) return ca < cb;
                ++pa;
                ++pb;
            }
            return *pa < *pb;
        }
        return false;
    });
    return opts;
}

const wchar_t* ui_font_family(ActiveLang lang) {
    switch (lang) {
        case ActiveLang::ZhTW: return L"Microsoft JhengHei UI";
        case ActiveLang::En:
        case ActiveLang::Ru:   return L"Segoe UI";
        case ActiveLang::ZhCN:
        default:               return L"Microsoft YaHei UI";
    }
}

UiLang active_to_core_lang(ActiveLang lang) {
    switch (lang) {
        case ActiveLang::ZhTW: return UiLang::ZhTW;
        case ActiveLang::En:   return UiLang::En;
        case ActiveLang::Ru:   return UiLang::Ru;
        case ActiveLang::ZhCN:
        default:               return UiLang::ZhCN;
    }
}

} // namespace fg::gui
