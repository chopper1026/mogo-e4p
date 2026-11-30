// UI 只操作同步快照；工作任务独占套接字和所有写入。/ UI consumes snapshots; one worker owns sockets and storage.
#pragma once
#include "read_sync_exchange.h"
typedef enum {
    RS_IDLE,
    RS_WIFI,
    RS_WAIT,
    RS_DISCOVER,
    RS_PAIR,
    RS_CONFIRM,
    RS_SCAN,
    RS_DONE,
    RS_FAILED
} rs_phase_t;
#define RS_PEER_MAX 8
#define RS_DEVICE_NAME_CAP 64
typedef struct {
    char ip[16], name[RS_DEVICE_NAME_CAP];
} rs_peer_t;
typedef struct {
    rs_phase_t phase, failed_at;
    char ssid[33], ip[16], name[RS_DEVICE_NAME_CAP];
    rs_peer_t remote, peers[RS_PEER_MAX];
    unsigned peers_n;
    rs_counts_t counts;
    rs_progress_t progress;
} rs_status_t;
/// 启动前台会话，不记住配对设备。/ Start a foreground-only session without remembering peers.
bool read_sync_start(bool host, bool ap, const char* peer_ssid);
/// 取独立 UI 快照。/ Copy the current UI snapshot.
void read_sync_status(rs_status_t* status);
/// 仅允许本网段设备。/ Select only a peer on the local subnet.
bool read_sync_choose(const char* ip);
/// 创建方明确允许交换记录。/ Host consent to exchange records.
void read_sync_confirm(void);
/// 前台已完成同步中页面的推屏，工作任务可继续。/ Foreground presentation finished; let the worker proceed.
void read_sync_scan_presented(void);
/// 局部刷新进度前请求工作线程停在安全检查点；超时或非交换期返回 false，此时应跳过本次局刷。
/// Park the worker at a safe checkpoint before partial progress refresh; return false on timeout or outside exchange.
bool read_sync_pause_for_refresh(unsigned timeout_ms);
/// 局部进度刷新结束后恢复工作线程。/ Resume the worker after a partial progress refresh completes.
void read_sync_resume_after_refresh(void);
/// 同步取消并交还工作任务，不关闭别人的 STA。/ Cancel and join without closing another owner's STA.
void read_sync_stop(void);
