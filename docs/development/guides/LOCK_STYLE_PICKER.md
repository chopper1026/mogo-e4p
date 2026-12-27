# 壁纸 / Wallpaper

设置 → 个性化功能 → 壁纸提供「待机壁纸」「关机壁纸」两个页签；切换页签不修改任何已保存选择。主页左侧预览当前浏览的样式，右侧黑底表示正在浏览，勾选表示已启用，保存成功后才更新勾选。下方只显示当前样式适用的选项。待机页点「自定义图片」或「透明书封」仅展开选项。其余样式点选即启用。两个页签各自记住日历版式、票根样式和背景，再次点选「日历」或「阅读票根」即可沿用。「简约时钟」沿用上次的[时钟方向](LOCK_CLOCK.md)，下方可切换竖屏（默认）或横屏，保存成功后更新预览。

浅睡锁屏自动显示充电状态。白底闪电显示充电进度，百分比已取整到 100% 但尚未确认满电时显示「充电中」。黑底「已满」表示本轮已确认满电，仍充电时保留闪电，停充后改为对勾。对勾不保证线仍连接，放电确认后移除。锁屏后再插线，静态壁纸可能要等约 30 秒才能检测到变化。充电不延后关机，关机画面不显示提示。

静态画面只为提示暂存 128×52 像素，通常位于右上角，日历放在顶栏中间。纯百分比变化每分钟最多局刷一次，状态变化优先。成功换图同步显示新提示，缓存保留原图。简约时钟沿用自身刷新区和电池位置。沿用电源轮询，密码输入暂停更新，不为此新增唤醒或设置项。

During light sleep, a white lightning badge shows progress. A rounded 100% without confirmation reads “Charging”. A black “Full” badge keeps the bolt while charging continues and uses a check mark when it stops. The check does not assert a cable connection. Confirmed discharge clears the badge. Static locks can take about 30 seconds to detect a cable. Charging preserves shutdown timing and the independent shutdown image.

Static locks temporarily save only the 128×52 badge region at the top right or between calendar headings. Percentage-only scans are limited to once per minute. Status changes take priority. Rotated art is cached without the overlay. Clocks use the existing battery position and refresh area. Updates use existing power polls and pause during PIN entry.

浏览自定义图片或透明书封时，主页与相册下方的「显示方式」均可选择「裁剪填满」或「完整显示」。裁剪填满按屏幕比例铺满并裁掉超出边缘的部分；完整显示保持图片原比例，缩放到屏幕内。普通壁纸留白，透明书封透出底页。两种显示方式分别保存，切换图片或重启后仍保留；壁纸旧设置默认使用裁剪填满，透明书封默认完整显示以保持既有行为。

自定义待机和关机壁纸在生成 16 级灰阶前会压深中间调，重点拉开高亮和浅灰之间的层次，并用有序抖动保留相邻灰阶之间的细节；纯黑、纯白和完整显示的白边不变。待机壁纸、缩图和密码背景的旧成品缓存会自动重建。透明书封在锁屏合成和选图缩图时仅对前景像素套用同一调色曲线与有序抖动，保留纯黑、纯白、原底页亮度与缩图棋盘，不改变既有抠图阈值；缩图和密码背景旧缓存自动重建。已保存的旧关机壁纸仍能显示，不需要原图；旧缓存只在显示前调色，不改写 TF 卡；对已经过初版调色的成品只补偿浅灰，不重复压深中间调。原图还在时，重新选图可在量化前调色，保留更多浅灰细节。已经是纯白的原图区域无法恢复细节。

Custom standby and shutdown wallpaper deepens midtones and widens the separation of near-white tones before ordered 16-level dithering, keeping pure black, pure white and white fit margins unchanged. Old standby, thumbnail and PIN backdrop caches rebuild automatically. Transparent covers apply the same tone curve and ordered dithering only to foreground pixels during lock compositing and thumbnail generation, preserving pure black, pure white, underlay brightness, thumbnail checkers and existing keying thresholds while invalidating older thumbnail and PIN backdrop caches. Existing shutdown art still works without its source; validated legacy pixels are toned in memory without rewriting the card. Art rendered with the first curve receives only the added highlight correction, not a second midtone adjustment. Reselect the source, if available, to apply the adjustment before quantization and retain more near-white detail. Detail already clipped to white in the source cannot be recovered.

点「更换图片」进入相册，每页三张。点左右箭头或在图片区滑动可循环翻页：末页向后回到首页，首页向前回到末页。末页不足三张时只显示剩余图片，预读首页；只有一页或没有图片时双箭头置灰，滑动不翻页。图片区以外横滑切换待机与关机。点图片应用；长按只放大查看，返回保留分页。相册中点「切换样式」或返回可回到主页，再返回退出壁纸设置。待机图片尚未加载时提示「加载后应用」，换页、切换目录或页签、另选、长按、返回、离页或锁屏均取消待应用的选择。坏图、无卡和保存失败保留原选择。系统字号100–200%参与排版，卡片文字受区域大小限制，长文件名截短。

目录扩展为 `/sdcard/pictures/wallpapers`（常规壁纸）、`/sdcard/pictures/covers`（透明书封）、`/sdcard/pictures/backgrounds`（阅读背景）及兼容旧目录 `/sdcard/pictures`、`/sdcard/images`、`/sdcard`，扫描全部 JPG/JPEG/PNG，不设64张固定上限并按文件名排序；目录数组按可用PSRAM动态扩展，内存不足时返回已经成功扫描的项目。待机壁纸与关机壁纸默认展示 `pictures/wallpapers`，透明书封默认展示 `pictures/covers`，阅读背景默认展示 `pictures/backgrounds`，三个选择器均支持一键在「当前专用目录 / 全部图片」间切换，方便老用户继续选取旧 `pictures` 散图。锁屏的「全部图片」包含上述三个专用目录和三个旧目录；阅读背景只浏览 `pictures` 及其三个专用子目录，两者均不递归。单个阅读背景目录无法读取时仍保留已读图片和范围切换，只有存储卡未挂载时才隐藏自定义图库。透明书封列出 PNG/JPG/JPEG。PNG保留原alpha；JPG/JPEG和不透明PNG按画布四角的主灰度估计纯色背景，再只从四角沿四邻接移除连通区域，因此黑色、灰色和彩色纯底也能透明，封闭的同色主体和只贴边不贴角的白色主体会保留。含真实alpha的PNG跳过颜色键控。由于设备最终显示灰阶，彩色背景按解码后的亮度处理；渐变或复杂纹理不承诺自动抠图。跳过隐藏文件、AppleDouble、目录、空文件、超过50 MiB的文件。透明书封可选择保留完整画布或按屏幕比例居中裁切；缩图棋盘代表透明区域，实际锁屏仍叠加当前页面。显示方式写入NVS，图层缓存按图片、旋转、画布尺寸、显示方式和键控算法版本区分，算法更新后自动重建旧缓存。阅读票根预览与锁屏使用真实最近阅读数据：书名优先读取用户重命名或 EPUB/MOBI/AZW3 书内真实元数据书名，仅在无元数据书名（如 TXT）时回退文件名；封面优先从书内原图按需在受限 PSRAM 预算内直接解码（全屏封面背景直解原生 684×1216，票内插图按原比例解码至最高 512×684；按书库变更、路径、大小和修改时间校验缓存，释放条件见下文），不可用或内存不足时回退 176×240 书架封面缓存并居中，无记录显示占位。拼贴预览为上次生成且校验有效的整帧快照，不为浏览设置扫描或解码整个书库；首次锁屏前可无预览。日历与时钟预览使用打开时的当前日期/时间，实际锁屏仍按各自现有规则生成。

待机与关机页可为各个可选样式独立设置「刷新方式」：**快速**先清屏一轮，再从白底以完整 48 相 GL16 输出；**标准**先清屏三轮，再以完整 48 相 GC16 输出。默认标准，推荐给大片白底、容易看出残影的壁纸；快速减少闪烁和等待。切换速度不应用图片、不重新生成缓存。失败不在同一次出图中重试。

透明书封、透明背景阅读票根与书架拼贴不显示选项，保留快速策略。待机时，透明书封和透明背景阅读票根都先叠加在当前页上，再清屏一轮，从白底以完整 48 相 GL16 输出，减少底字残影。只有主动拼贴已显示圆锁且屏幕历史可靠时才跳过额外清屏。关机票根的同名透明背景仍落在独立白底，不保留锁屏前的页面。文件管理打开 TF 图片、壁纸长按大图和自定义阅读背景全屏预览固定用快速，预览不修改壁纸偏好；普通缩略图及内置对比图不受影响。

Each eligible standby/shutdown style remembers its own setting: **Fast** clears once and presents from white with complete 48-phase GL16; **Standard** clears three times and presents with complete 48-phase GC16. Standard is the default and helps limit ghosting on large white backgrounds. Changing refresh mode neither applies the art nor rebuilds caches. Failed draws do not retry inline.

Transparent covers, transparent-background tickets and library collages keep the existing fast policy and have no selector. For standby, transparent covers and transparent tickets both composite over the current page, clear once and present with full 48-phase GL16 from white to reduce text ghosting. Only manual collages with a visible lock badge and valid display history skip the extra clear. The transparent shutdown ticket still uses its independent white canvas. Full-size SD previews from Files, the wallpaper picker and the custom reading-background gallery always use Fast without changing preferences; ordinary thumbnails and built-in test art are unchanged.

## 阅读票根样式 / Reading Ticket Styles

旧版裁纸缺口单样式阅读票根已移除。阅读票根现内置 **10 款矢量样式**，分四大类，票面排版与矢量图案基于 684×1216 4bpp 灰阶帧缓冲原地绘制、零堆分配，书名优先采用书内真实元数据书名（或用户手动重命名，仅 TXT 等无元数据格式回退文件名），封面按需直接解码原生分辨率（背景 684×1216、票内插图最高 512×684，不支持内嵌封面或内存受限时回退书架缓存），未同步日期时不编造今日记录：

- **邮票（3 款）**：典藏邮票（默认）、小型张（含近 21 日阅读节律柱图）、手撕联票（含撕裂线与 DataMatrix 二维码）。
- **信封（1 款）**：火漆信封（短款紧凑底部，带立体火漆进度章）。
- **横腰封（3 款）**：经典横腰（左黑右白）、双色横腰（居中黑眉配小封面）、极简横腰（底缘窄带配菱形进度尺）。
- **竖腰封（3 款）**：题签竖腰（右侧传统竖排）、中轴竖腰（居中藏书票与 Code128 条码）、撞色竖腰（左侧 7:3 黑白竖带）。

封面背景和票内插图同时需要生成时，优先共用解码后的源图，按各自的比例独立裁切和采样。硬件基线 JPEG 复用整帧，渐进 JPEG 复用原有亮度平面。PNG 仅在原尺寸灰度平面不超过 4 MiB、分配前预计仍能留出 2 MiB PSRAM 时复用。其余情况或共享失败时仍分别解码。原生竖屏背景使用临时 4 KiB 查找表，保留对比度和每个像素的抖动相位，申请失败时逐像素绘制。查找表用完即释放，清屏和刷新波形保持原样。

When both images are needed, the background and inset share a decoded source and keep independent crops and sampling. Baseline JPEG uses the hardware frame and progressive JPEG uses its existing luma plane. PNG shares a native gray plane only when it fits within 4 MiB and leaves an estimated 2 MiB of free PSRAM. Other cases and failed attempts use independent decodes. A temporary 4 KiB portrait table preserves contrast and per-pixel dither phase, with scalar drawing on allocation failure. The table is freed after drawing. Clearing and refresh waveforms stay unchanged.

待机选择封面背景票根后，退出预览或完成锁屏时，若剩余 PSRAM 至少为 4 MiB，可为最近一本书保留高清灰度背景和样式所需的独立插图，合计最多 1,181,952 字节。缓存命中时跳过对应图片的提取和解码，按当前方向、对比度和抖动重新绘制，并更新日期与阅读进度。WebP 首次生成仍按两种裁切分别解码。书库变更、路径、大小或修改时间不匹配时重新生成，换卡、USB 存储交接和内存清理时释放。缓存仅存在于内存中，重启后首次使用需重新生成。邮票实心区域整块填充，边缘保留逐像素的齿孔、撕口、描边与阴影。

For standby tickets with a cover background, closing the picker or drawing a lock can retain one book’s gray background and any required inset if at least 4 MiB of PSRAM remains free. The two planes total at most 1,181,952 bytes. Hits skip extraction and decoding for the cached images. Each draw applies current rotation, contrast and dithering and updates the date and progress. A cold WebP render still decodes separate crops. Library revision, path, size or modification time mismatches trigger regeneration. Card changes, USB storage handoff and memory cleanup release the planes. They never persist across reboots. Stamps fill the solid interior in bulk and preserve pixel-level perforations, tear notches, outlines and shadows.

在待机壁纸或关机壁纸下浏览「阅读票根」时，下方新增「票根样式」入口行显示当前样式名，点击进入三图样式画廊：顶部标题切换为 `< 阅读票根`（左上角返回，不重复放置「切换样式」行），画廊栏左侧可在「全部样式 / 邮票 / 信封 / 横腰封 / 竖腰封」间循环筛选，支持箭头及左右滑循环翻页、下方同步调整「票根背景」与可选「刷新方式」；点选即保存并启用，长按可进入 504×896 大图预览。选图器批量预览共用已解码的高清封面，离页时仅按上述规则保留待机票根所需的图片。待机与关机的票根样式分别记忆（NVS `read_pico/ticket_style` 与 `read_pico/off_tkt_style`，v69 备份随迁移），密码锁背景缓存按背景与样式编号隔离并自动失效旧锯齿票根缓存。

The legacy scalloped ticket face has been removed in favor of **10 built-in vector styles** across four categories (3 Stamps: Classic, Souvenir Sheet with 21-day rhythm, Stub with tear line and DataMatrix; 1 Envelope: Short Wax-Sealed; 3 Horizontal Obis: Classic, Centered Split, Slim; 3 Vertical Obis: Spine Classic, Centered Ex-Libris with Code128, Left Split). Style layouts draw directly into the 684×1216 4bpp framebuffer without heap allocations or fabricated unsynced dates; titles prefer explicit user renames or embedded book metadata (EPUB/MOBI/AZW3) before falling back to filenames (e.g., TXT), and embedded covers decode directly to native 684×1216 backgrounds and up to 512×684 aspect-preserving insets within bounded PSRAM (shared during previews and eligible for standby reuse as described above, with a shelf-cache fallback). Under Reading Ticket on either the Standby or Shutdown tab, tapping **Ticket Style** opens a three-up visual gallery titled `< 阅读票根` (no duplicate switch-style button) with category filtering (`All` / `Stamps` / `Envelopes` / `Horizontal Obi` / `Vertical Obi`), wrap-around paging, inline background/refresh toggles, tap-to-apply, and long-press full preview. Standby and shutdown styles persist independently (`read_pico/ticket_style`, `read_pico/off_tkt_style`, portable backup v69) and isolate PIN backdrop caches from legacy scalloped frames.

## 自定义待机壁纸轮换 / Custom Standby Rotation

在 **待机壁纸 → 自定义图片 → 自动轮换** 中，可让 TF 卡 `pictures/wallpapers` 里的图片按文件名循环或随机轮换。默认关闭。「按锁屏次数」可选 1、2、3、5、10 次；选 3 次时，第 4 次锁屏换图。「按锁屏时长」可选 5、15、30 分钟或 1、2 小时；仅在连续浅睡期间换图，会增加耗电，解锁后重新计时。轮换不推迟定时关机，也不改变关机壁纸。设置与进度随重启保留，不随配置备份迁移。

- 开启即应用自定义待机图片。首选「每次锁屏」和随机顺序，次数和时长分别记忆。手动选择目录内的图从它重新开始，手动选择目录外的图改为固定显示。长按、预览、密码重绘不计次。关机壁纸和透明书封没有轮换入口。
- 仅使用专用目录直属 JPG/JPEG/PNG。按文件名循环，或用种子重建每轮的随机排列；目录不变时一轮用完再洗牌，避免跨轮连着显示同一张。缩略图按相同顺序预告接下来最多三张及其使用时段。损坏的原图在实际解码时跳过，只有一张可用时保持原图；入锁没有可用图时使用内置画面。
- 在锁屏事件路径获取目录，非换图的计次锁屏优先复用当前图。浅睡期间定时换图沿用取景与刷新偏好，不打开前光、触摸或网络，不把计时器当作解锁。临时保留一帧用于失败回退，换图后释放，不反复写入单图缓存。密码验证期间不换图，取消验证后从最近显示的图重新计时。定时关机与换图同时到期时直接进入关机流程。

Rotation is opt-in for custom standby only. Use 1/2/3/5/10 locks per image or 5/15/30/60/120 minutes during uninterrupted locked sleep. Only direct JPG/JPEG/PNG files in `pictures/wallpapers` participate. The preview and lock path share filename order or a seeded shuffle without consecutive repeats across cycles. A manual pick inside the folder restarts the cycle; an outside pick disables it. Skip unreadable images, keep a sole valid image and fall back to built-in art at entry if none work. Timed changes use extra power but never resume input, reset the shutdown deadline or bypass the PIN. Canceling PIN entry resumes from the most recent art. Local progress survives reboot, not settings restore.

## 书架拼贴 / Shelf Collage

待机和关机使用同一套排版。排除隐藏书籍后，按最近打开时间从新到旧取最多 15 本，时间相同时依次按书名、路径排序。优先在画面中心和常见竖版封面的主要可见位置放不同的书，最边缘的封面可能被裁切。需要重复时尽量拉开同一本书的距离，满 5 本时同排不重复。不同文件即使使用相同的封面图，也按不同的书处理。右下角显示书库总数。

Standby and shutdown share the same layout. Up to 15 non-hidden books are ranked by last open time, then title and path. Distinct books fill the most visible positions for typical portrait covers first. Edge covers may be cropped. Copies are spaced apart, with no duplicates within a row for five or more books. Files sharing artwork still count as separate books. The lower right shows the library total.

## 书籍封面 / Book Cover

在待机或关机页签点「书籍封面」即可启用，两页独立保存。显示当前或最后阅读的书的封面，不叠加书名、作者或书摘。在下方「显示方式」点「裁剪填满」可按原比例居中裁切铺满屏幕；「完整显示」保留整张封面，为默认选项。取景与自定义图片互不影响。左侧预览使用当前取景的真实缩图，已准备的同取景缩图可跨页签复用。封面不可用时显示「暂无封面」，不借用书架拼贴或系统默认的预览。关机提示仍可独立开关，开启时显示在屏幕底部中央。

Select Book Cover on either tab to enable it independently for standby or shutdown. The current or last-read cover has no title, author or excerpt overlays. Use the framing row below the preview to center-crop to fill the screen or contain the entire cover (default); both preserve its aspect ratio and are independent of custom image framing. The preview on the left reuses prepared thumbnails across tabs when framing matches. Missing covers show their own unavailable state. The optional shutdown notice remains at the bottom center.

EPUB/MOBI 优先读取书内封面；灰阶解码限制为 560×1000（完整显示）或一屏 684×1216（裁剪填满），回退到已有完整比例封面缓存或生成封面（如 TXT）。读取前后核对书源；无最近记录、书源消失或准备失败时，待机显示内建锁屏，关机显示系统默认，不修改选择。PIN 冷启动重新读取封面，不沿用上次的密码背景。第一张真实封面可能需要读卡和解码。

EPUB/MOBI prefer embedded artwork, with grayscale output bounded to 560×1000 (contain) or one 684×1216 panel (crop to fill), then an existing proportional thumbnail or a generated cover (such as TXT). A missing/changed source or preparation failure uses the built-in standby/shutdown face without changing the saved choice. Cold PIN boot rebuilds the cover instead of reusing an old frame. First display may require card I/O and image decoding.

## 独立关机壁纸 / Independent Shutdown Art

「关机壁纸」提供自定义图片、阅读票根、书架拼贴、日历、书籍封面和系统默认六种样式，不再提供留白；旧留白配置自动迁移为系统默认。系统默认显示「mogo 已关机」及开机提示。其余样式可开关关机提示，开启时在底部居中显示 36 px 单行提示，避开拼贴右下角书籍数量及其描边。使用与待机壁纸分别保存的选择。票根背景可选纯白或封面背景，日历可选老黄历或万年历，两项均不修改待机页设置。关机时使用最新阅读记录、书架封面或当前日期生成；无可用素材或生成失败时使用系统画面。拼贴预览沿用上次成功生成的快照。
The shutdown tab offers custom wallpaper, reading ticket, shelf collage, calendar, book cover and the built-in face. The optional 36 px single-line bottom-center notice leaves the collage count and outline untouched. Retired white settings migrate to the built-in face. Ticket backgrounds and calendar variants are saved independently of standby art. Shutdown generates current content and falls back to the built-in face if unavailable; collage previews use the last valid snapshot.

自定义壁纸可选裁剪填满或完整显示；完整显示按原比例缩放、四周留白。自定义图片在选图并成功保存 TF 缓存和设置后启用。其余关机样式点选即启用，日历沿用上次的版式，阅读票根沿用上次的样式和背景。保存过程中取景与提示开关不改写待提交的图片。另选、翻页、长按预览、切换目录或页签、返回、离页或失卡取消尚未提交的选择；失败保留原选择。
Custom art supports independent crop/contain framing. Browsing does not enable it; completed image preparation and a successful save apply it. All other shutdown styles activate on tap. Calendar reuses its last layout and Reading Ticket keeps its last design and background. Navigation and media loss cancel unpublished work; failures retain the prior selection.

电源菜单关机和待机方式「彻底关机」直接显示关机画面；仅浅睡继续显示原锁屏，定时浅睡在10/30/60分钟到期后切换关机画面再断电，提前唤醒取消本轮倒计时。时钟在浅睡中更新，关机后使用静态关机图；重启沿用重启画面。关机画面推屏失败不执行断电；断电交接失败时，菜单关机返回可操作原页，锁屏/定时入口恢复受密码保护的锁屏等待，不因超时解锁。
Menu shutdown and immediate-off standby present shutdown art directly. Light sleep retains its lock; timed sleep switches to shutdown art at expiry before powering off, while early wake cancels that countdown. Restart retains its own face. A failed present blocks power-off; failed handoff restores the current page or protected locked waiting, never an unlocked timeout.

所有关机样式（包括系统默认及坏图回退）先备好画面，再按所选关机样式的刷新策略输出。各样式仍与待机壁纸独立选择。/ Shutdown art, including default and fallback images, is prepared first and uses the configured refresh policy of the selected shutdown style. Selection remains independent of standby art.

`services/shutdown_wallpaper` 使用独立可取消的优先级1、12 KiB任务，将所选 JPG/JPEG/PNG准备成684×1216、4bpp标准竖屏画布。解码输出不超过一屏像素，工作内存通过内存管理器分配。只写非活动TF槽 `/sdcard/.readpico/shutdown/0.bin` 或 `1.bin`，完整写入、同步并关闭后才让UI提交单个NVS配置 `read_pico/off_art`；两槽总占用约813 KiB，不写机内图片缓存、不改变分区。失败、取消或NVS提交失败不覆盖活动图片。读取核对尺寸、模式、图片身份、精确长度及像素校验和，损坏、缺失或内存不足时使用系统关机画面。
An independent cancellable worker prepares a canonical portrait frame and writes only the inactive SD slot. The UI publishes one NVS configuration after a complete synced write. Two slots use about 813 KiB on the card, with no internal image writes or partition changes. Exact length, identity, framing and pixel checksums protect reads; absent/corrupt caches or allocation failure use the built-in face.

关机图片在读取或准备新图前检查TF卡是否存在且已挂载；不自动重挂、格式化或回退到机内存储。目录仅在写入时按需创建，读取不创建目录。保存失败按TF卡未就绪、空间不足、目录不可用、内存不足、源图读取/解码、写入/同步或设置提交分别提示，并保留已保存选择；后台记录失败原因用于设备诊断。
Before loading or preparing art, check that the card is present and mounted; never remount, format or redirect images to internal storage. Create cache directories only for writes. Distinguish card readiness/space, directory access, memory, source decoding, write/sync and settings failures while retaining the saved choice; worker warnings support device diagnosis.

自定义图片保存后，重启可从同卡缓存恢复，关机前直接读取成品，不重复解码原图；原图删除不影响已经保存的成品。拔卡、换入没有匹配缓存的卡或缓存损坏时使用系统关机画面，不改已保存选择；恢复可用缓存后继续显示原图。票根与拼贴生成可读取TF上的阅读素材，日历使用本机时间。切换裁剪方式须重新读取原图；原图缺失时保留先前画面及方式。缩图可从TF画布后台恢复，绘图回调不读文件。USB、重挂和睡眠通过 `storage_jobs_quiesce` 先收齐关机图片任务。旧开发版机内缓存不再读取或迁移，更新后重新选图保存到TF卡；旧机内文件不由此服务自动删除。v47设置备份格式不变，包含选择、取景、票根背景、日历版式、提示开关、源路径和缓存身份，不包含像素；恢复后缓存不匹配时回落系统画面，重新选图可重建。
Saved custom art reloads from the same card after reboot and uses its prepared frame at shutdown without decoding the source again; deleting the source does not invalidate saved art. Missing, mismatched or corrupt card caches use the built-in face without changing settings and recover when the valid cache returns. Ticket/collage may read card sources; calendar uses local time. Reframing needs the source, and failure retains prior art and fit. UI painting remains file-free and storage handoffs join the worker. Old development-only internal caches are neither read, migrated nor automatically deleted: reselect once to save on SD. Settings backups omit image pixels; absent/mismatched pixels fall back safely until reselected.

## 加载与缓存

选图期间，`services/lock_style_images` 的后台任务独占目录扫描、图片文件读取、缓存与解码工作；一个优先级1、12 KiB栈任务，不调用字库、不写显示缓冲。UI事件只提交请求，`tick`接收结果，`render`只绘制已有像素。主页只请求已选图片或准备当前浏览的内置样式，关机自定义图片通过独立的关机服务读取已保存的 TF 成品。相册先探测缓存再解码缺图，当前三张优先，预读下一页最多三张；长按仅请求单张大预览。

后台结果不逐张推屏。当前可见文件全部成功或失败、内置样式准备结束后，设置页只返回一次 `APP_REDRAW_FULL`；缩略图批次仍由主循环按产品均衡配置整屏GC16清刷，与手动刷新共用出口，包含文字、状态栏和底栏。下一页预读不参与等待，也不触发刷新。准备过程继续接收输入；用户主动换分类、翻页或点选仍即时响应。命中全部缓存且内容没有变化时，重新进入只绘制进入页面所需的一帧，不追加加载刷新。

- 缩略图160×284、4bpp，每张22,720字节；内存LRU最多12槽，内置样式另保留最多9张同尺寸小图。普通离页保留已完成小图与目录，重新进入立即绘制，再由后台核对源文件大小和mtime；没有变化不重读像素、不重新解码。目录项按项目增加对应的PSRAM占用，不再受64项目录上限约束。大预览解码342×608、4bpp，显示放大，最多保留一张，离页释放大图和背景工作区。
- 内置样式按字体、字号、对比度及内容身份失效；票根跟随阅读数据代次和日期，日历跟随日期，时钟跟随分钟和方向，拼贴跟随最近成功保存的快照代次。重进时先显示保留的小图，只在浏览到失效项时重建。文件任务只发布新结果，旧像素由UI取回目录并检查身份后释放，避免绘图借用悬空。
- TF缓存为 `/sdcard/.readpico/thumbnails/000.bin`–`127.bin`，总上限约2.78 MiB及一个临时文件。直接映射冲突会重建，不会取错图。
- 缓存头校验路径、文件大小、mtime、画布尺寸、取景与透明合成模式、算法版本、精确载荷长度和内容校验和；解码前后重新核对源文件身份。写入先临时文件，完整关闭后替换目标；TF只读或写失败仍显示已解码像素。自定义图片与透明书封的完整显示/裁剪填满分别使用不同缓存项，不会复用错误取景。
- JPEG缩放解码、PNG逐行解码，只输出目标大小；不创建源图大小的像素平面。透明书封的JPG直接写入灰阶图层并使用不透明alpha，不生成中间PNG。PNG读取/行循环、JPEG读取/MCU及渐进式JPEG读取/seek检查取消，不影响其他使用默认解码入口的调用方。
- 每轮请求有独立代次；取消结果不发布。离页与锁屏暂停队列但保留已完成小图；介质丢失、重新就绪和USB交接使缓存失效，即使当前不在选择器也会推进缓存代次。`storage_jobs_quiesce`在USB、重挂、睡眠/关机前等待实际文件句柄交还，超时交回原有失败路径，不强杀任务。

第一次浏览未缓存的大图片仍需要读卡和解码。PNG文件即使输出小图也需要处理压缩行；缓存不能消除第一次读图成本。内存缓存跨页面复用，重启后文件缩图从TF缓存恢复；内置样式重新生成。同路径、同大小且同mtime的外部覆盖无法只凭元数据识别，需删除对应缩略缓存或改变时间/大小。缓存可安全删除，随后自动重建。

## 验证

```sh
python3 tools/run_reader_baseline.py wallpaper_rotation metalio_drivers wallpaper_cache shutdown_wallpaper power_dialog lock_cover lock_style_images lock_style_ui image_stream settings_backup lifecycle storage media lock_style sleep_power loop lock lock_clock font_policy
python3 tools/lock_style_ui_host_test.py --output build/lock-style-ui
idf.py --preview build
```

关机回归覆盖独立设置、v47独立生成选项、v46迁移/旧版备份、同卡重启读取、无卡/未挂载/换卡回退、只读/满卡/目录错误、解码中失卡、TF双槽故障保护、解码/写入/同步/内存/任务失败、过时结果取消、坏缓存、关机失败恢复和定时截止点。宿主测试覆盖主页与相册切换、预览逐层返回、取景缓存隔离、无IO绘图、跨页面缓存复用且不追加刷新、分批完成只触发一次整屏定稿、不可见预读不刷新、日期/阅读/拼贴身份失效、缓存命中跳过解码、缓存先行、取消/过时代次、损坏和源文件变化、内存/任务失败、有界目录及LRU、透明画布、字号/点击边界、待应用取消和失卡。真实流式测试需要Pillow与libpng（可传 `--png-prefix`）。截图中的书籍、图片、日期和电量可使用确定性样本；宿主耗时不能代替S31+TF卡的首次/缓存翻页时延、触摸响应与墨水屏残影验收。
