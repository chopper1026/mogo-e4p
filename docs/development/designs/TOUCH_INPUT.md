# 触摸采样与有限回放 / Touch sampling and bounded replay

## 用户可见行为 / User experience

当排版或推屏阻塞主循环时，独立采样继续运行。恢复后只处理仍属于当前界面且在有效期内的触摸。比如打开一本书用了 1.5 秒，在封面上补点的几下不能在正文翻页。新画面就绪后不用再等固定的冷却时间。正常跟手调节和已配置的按键手势仍按采样时间判断。

Sampling continues during layout and display stalls. Only timely contacts for the current surface can start an action. Repeated cover taps cannot turn pages after a book opens. No timed lockout follows presentation. Live adjustments and key gestures continue to use sample time.

## 数据路径 / Input path

[采样任务](../../../main/app/touch_sampler.c)每约 5 ms 保存一帧，512 帧约覆盖 2.56 秒。时间戳是开始读取触摸芯片时的单调毫秒数。队列容量只决定能保留多少轨迹。环形覆盖或读错后的第一帧标记为中断。

[主循环](../../../main/app/app_loop.c)每轮读取一次待处理帧数，消费量不超过这次快照。回调中产生的帧交给后续批次。队列、单帧和直读共用[接触筛选](../../../main/app/app_input.c)，随后执行阅读禁触、坐标变换、覆盖层、底栏、盖板键与手势分发。实体上键和蓝牙输入独立处理。

The sampler timestamps the start of each read in monotonic milliseconds. Its 512 entries cover about 2.56 seconds at a nominal 5 ms period. Errors and overruns flag a discontinuity. Each loop iteration bounds work by the initial queue count. The same gate precedes screen lock, rotation and dispatch for queued and direct input. Up and BLE input remain independent.

## 判定顺序 / Admission rules

| 条件 / Condition | 行为 / Result |
| --- | --- |
| 切换目标或采样断裂 / Target change or interruption | 取消旧跟踪，隔离到真实抬手。仅开快捷层的原下拉可由该层继续持有。/ Cancel and wait for physical lift. The quick layer may retain its opening pull. |
| 持续可见的主页面底栏 / Continuously visible root tabs | 仅在四个主页面间保留队尾最后一次单指选项，最多 1500 ms。点回当前页则不再切换。/ Honor only the final single-finger choice across visible roots for up to 1500 ms. Choosing the current tab cancels the switch. |
| 普通起手早于或等于落屏毫秒 / Down at or before the cutoff | 整段丢弃，移动或抬手不能重新激活。/ Reject the entire sequence through lift. |
| 普通新起手延迟超过 300 ms / New down older than 300 ms | 即使后半段仍新也丢弃。/ Reject even if later samples are fresh. |
| 批首或新起手延迟超过 100 ms / Batch head or down older than 100 ms | 同批至多接纳一次普通接触。已有有效接触优先。可见键盘区域和待判双击的同键第二次按下仍按序处理，过期与界面检查不豁免。/ Admit at most one ordinary contact, counting an existing gesture first. Visible keyboard keys and matching second presses retain order within the same age and target limits. |
| 正常短延迟 / Short delay | 逐帧识别，保留中间位移和折返。/ Preserve the full path including reversals. |
| 先按住再长阻塞 / Stall during an admitted hold | 批首超过 300 ms 时，允许已接纳的页面短按在原目标完成。普通短按须在 500 ms 前抬手。已捕获的连续单指拖动可在原目标正常松手。仍按住时继续跟踪。断帧、多指、已结束的过期长按不补发。/ Beyond 300 ms an admitted page press may finish on the same target if it lifted before 500 ms. Captured single-finger drags can finish later on the same target. Continue tracking a held contact. Reject gaps, multiple fingers and expired completed holds. |

100 和 300 ms 是产品初值，分别控制限量和过期，等于阈值时仍按较宽松一侧处理。手势识别、500 ms 长按和双击窗口本身不变。无新采样时沿用上帧时间。取消清理控件和跟踪状态，不伪造一次成功释放。

The initial thresholds use strict greater-than comparisons. Hold, swipe and double-press recognition retain their original timing. A reused frame cannot advance a hold. Cancellation clears tracking without synthesizing a successful release.

## 界面边界 / Presentation boundaries

- 同步整页或全刷完成后保守地作废旧起手，包括同页重绘。导航完成、电源弹窗出现、快捷层开合或高度变化、锁屏返回也设立截止点。以同步呈现返回作为时间依据，无法直接测量最后一个像素的光学稳定时间。
- 局刷改变交互目标时，页面通过 [app_desc_t](../../../main/app/app.h) 的纯查询 `touch_scope` 区分子页和确认状态。`keyboard_top` 只在键盘可见时返回上沿。键盘布局或屏幕方向变化也会更新边界。新增局部弹层应登记状态，并测试一次按下横跨落屏的情况。
- 普通局部反馈和没有换层的滑杆移动保留轨迹。阅读关闭触摸时沿用原有盖板三键豁免。失卡、切页、锁屏和电源弹窗保留原有取消流程。

Page and full refreshes conservatively fence old starts even on the same page. Navigation, power dialogs, quick-layer height changes and unlock establish boundaries too. Completion means synchronous presentation returned, not optical settling. Partial transitions use pure page queries for view identity and visible keyboard bounds. New partial overlays must identify changed targets. Local feedback and slider motion keep their paths.

### 按下反馈与底栏快切 / Press feedback and rapid tab switches

首页和书架在按下时可能同步推送局部反馈。按下已经通过筛选时，按采样时间判断首次抬手，不因反馈耗时超过 300 ms 而取消正常短按。队列预览只读到该次抬手，后续连点仍受限量规则约束。长按已触发或控件独占拖动时不使用短按豁免。手势识别器仍检查移动轨迹和最终目标。

底栏图标在四个主页面之间位置与含义不变。记录它连续可用的起点，最新一次起手必须落在该区间内。后续出现其他接触、断帧、多指或溢出就放弃较早的选项。1500 ms 是依据首轮切页耗时设置的独立上限，仍需真机调校。子页、弹层、锁屏、非竖屏、USB 存储独占和从内容区拖入均不能使用这项例外。旧坐标不下发给新页面内容。

Home and shelf press feedback may stall the loop. For an admitted short page press, inspect only the path through its first lift. Replay that path through gesture recognition. Subsequent taps still face the batch limit. Already-fired holds and captured drags do not get this exception.

A continuous portrait root bar has stable targets. Only its latest valid down survives a transition. A newer contact, a gap, an overrun or multiple fingers invalidate the older choice. The initial 1500 ms cap reflects observed transition times and needs device validation. Subviews, overlays, lock, USB storage and drag-ins are excluded.

## 阅读与连续调节 / Reading and continuous controls

已捕获的滑杆点按和拖动共用释放事件。即使局刷导致批首延迟超过 300 ms，也只跟踪原来连续的单指到首次抬手。断帧、多指或目标变化仍取消，后续起手仍受限量规则约束。[章内进度条](../../../main/apps/app_book.c)从点按处或上次采纳的位置累计横向位移，满 4 px 才更新预览值。松手沿用同一规则，拖到轨道两端可直接选中首尾。

A captured rail tap or drag ends on its first valid lift, even when a preview delays the batch by over 300 ms. Gaps, multi-touch and target changes still cancel the contact. Subsequent presses remain subject to the batch limit. The chapter slider measures horizontal motion from the press or last accepted position. Preview and release both use a 4 px threshold, with direct access to either endpoint.

[正文翻页](../../../main/apps/app_book.c)只在同章、正文布局稳定、同方向相邻页可见且已在当前排版内时允许预输入。越过章界、切片边界或遇到隐藏页时，需要在新画面重新操作。

[主循环](../../../main/app/app_loop.c)只检查本次翻页开始后起手的手势，以软件推屏返回为落屏时刻。落屏前完成的同向点按或滑动最多合并为一次，最后一次有效抬手须在落屏前 200 ms 内。若手指在落屏前 80 ms 内按下且仍未抬起，后续轮次只跟踪这个触点，允许在落屏后 80 ms 内以同向短点按结束。主循环不等抬手，跨过落屏的滑动不补翻。处理时抬手已超过 300 ms 也丢弃。

只传递翻页方向，旧坐标不能触发新页的链接或控件。九格只承认上一页和下一页。快捷层、边缘返回和底部上滑工具栏优先。反向、其他动作、达到 500 ms 的接触、触摸禁用、采样中断、多指、超时未抬手、界面或方向变化及新的触摸都会取消预留。补翻期间不能再预留。

[快捷层前光](../../../main/app/app_quick_layer.c)实时操作即时跟随，积压拖动保留最新硬件值，正常释放或批末应用，沿用松手、关闭或读错保存当前预览的规则。排版滑杆继续按[显示刷新契约](DISPLAY_REFRESH.md)局部预览，正常松手才提交。

A stable same-chapter turn may buffer one visible adjacent page in the same layout and slice. Accept contacts that begin after the turn starts. Merge matching taps or swipes completed within the final 200 ms before software presentation returns. A contact starting in the last 80 ms may finish as a matching tap in the next 80 ms. Check subsequent ticks without waiting. Reject swipes spanning presentation and lifts older than 300 ms.

Pass only the direction. Respect edge actions, toolbar gestures and configured turn zones. Cancel on reversal, another action, a contact lasting 500 ms or longer, touch lock, sampling gaps, multiple fingers, expiry, screen or orientation changes, or newer touch input. A buffered turn cannot queue another.

Frontlight replay applies the final value on release or batch completion. Live feedback and existing persistence rules remain in effect.

## 回归入口 / Regression entry points

按[上手指南](../../ONBOARDING.md)设置环境，使用 `tools/run_reader_baseline.py` 的 `input`、`loop`、`routing`、`quick`、`power_dialog`、`controls`、`tap_grid`、`orientation` 和 `text_input` 套件。设备验收另测连续翻页、跨章、确认框、快捷层、双击、键盘及拖动手感。

Use the documented host runner and suites above. Device response, optical completion and perceived latency require separate hardware testing.
