
# 与 main/time/time_service.c、main/services/weather_service.c、main/ota/ota_auto.c 的计时器语义一一对应
CLOCK_INTERVAL = 6 * 3600
CLOCK_RETRY_US = 5 * 60 * 1000000
WEATHER_RETRY_US = 5 * 60 * 1000000
WEATHER_MAX_AGE_SECONDS = 10 * 3600  # 同 weather_model.h 的 WEATHER_MAX_AGE_HOURS
AUTO_INTERVAL_US = 12 * 60 * 1000 * 1000

class TimeService:
    def __init__(self):
        self.last_sync = 0; self.next_attempt = 15_000_000; self.boot_attempts = 0
    def note_success(self, utc):
        self.last_sync = utc; self.boot_attempts = 0; self.next_attempt = 0  # 6 小时节奏由 last_sync 决定
    def catchup(self, now_us, now_s, utc, ok):
        if ok and utc: self.note_success(utc)
        else: self.next_attempt = now_us + CLOCK_RETRY_US
    def due(self, now_us, now_s):
        if now_us < self.next_attempt: return False
        if self.last_sync and now_s >= self.last_sync and now_s - self.last_sync < CLOCK_INTERVAL: return False
        return True

class Weather:
    # fetched/serve 来自服务端载荷（s_result.clock 同源），不是 app_weather_now() 的折算值。
    # fetched/serve come from the server payload (same clock as s_result.clock).
    def __init__(self):
        self.next_attempt = 0; self.fetched = None; self.serve = None
    def catchup_request(self, now_us):
        self.next_attempt = 0           # 补跑这一轮不落冷却
    def settle(self, now_us, has_forecast, fetched_s=None, serve_s=None):
        self.next_attempt = 0 if has_forecast else now_us + WEATHER_RETRY_US
        if has_forecast:
            self.fetched = fetched_s; self.serve = serve_s
    def valid(self, now_s):
        # weather_model.c 的 weather_forecast_valid 关键条件
        if self.fetched is None: return False
        return (self.fetched >= 1704067200 and self.fetched <= now_s + 120
                and self.serve is not None and self.serve > now_s)
    def due(self, now_us, now_s):
        if now_us < self.next_attempt: return False
        if not self.valid(now_s): return True
        return now_s >= self.fetched + WEATHER_MAX_AGE_SECONDS

class Ota:
    def __init__(self):
        self.next_us = 15_000_000; self.last_attempt = 0; self.attempted = False
    def settle(self, now_us, now_s, state):
        done = state in ("available", "latest")
        self.next_us = now_us + (AUTO_INTERVAL_US if done else 5 * 60 * 1000000)
        if done:
            self.attempted = True; self.last_attempt = now_s
    def due(self, now_us, now_s):
        if now_us < self.next_us: return False
        if self.attempted and self.last_attempt and now_s - self.last_attempt < 12 * 3600: return False
        return True

H = 3600 * 1000000
results = []

# 1) 对时：补跑成功 → 立刻不再 due，6 小时后才 due
t = TimeService(); t.last_sync = 1_800_000_000; t.next_attempt = 0
t.catchup(100 * H, 1_800_000_000, 1_800_000_000, True)
results.append(("time/success-not-due", t.due(100 * H, 1_800_000_000) is False))
results.append(("time/success-due-at-6h", t.due(106 * H, 1_800_000_000 + CLOCK_INTERVAL) is True))
# 2) 对时：补跑失败 → 5 分钟内不再 due，之后才 due
t2 = TimeService(); t2.last_sync = 0
t2.catchup(200 * H, 1_800_000_000, 0, False)
results.append(("time/fail-cooldown-blocks", t2.due(200 * H + CLOCK_RETRY_US - 1, 1_800_000_000) is False))
results.append(("time/fail-due-after-cooldown", t2.due(200 * H + CLOCK_RETRY_US, 1_800_000_000) is True))
# 3) 天气：补跑成功 → 内置 6 小时刷新从头算
w = Weather(); w.catchup_request(300 * H); w.settle(300 * H, True, 1_800_000_000, 1_800_000_000 + 3600)
results.append(("weather/success-not-due", w.due(300 * H, 1_800_000_000) is False))
results.append(("weather/serve-expired-due", w.due(306 * H, 1_800_000_000 + 3600) is True))
# 4) 天气：补跑失败 → 5 分钟冷却
w2 = Weather(); w2.catchup_request(400 * H); w2.settle(400 * H, False)
results.append(("weather/fail-cooldown", w2.due(400 * H + WEATHER_RETRY_US - 1, 1_800_000_000) is False))
results.append(("weather/fail-due-after", w2.due(400 * H + WEATHER_RETRY_US, 1_800_000_000) is True))
# 5) OTA：补跑查到清单 → 12 小时从头算
o = Ota(); o.settle(500 * H, 1_800_000_000, "latest")
results.append(("ota/success-not-due", o.due(500 * H, 1_800_000_000) is False))
results.append(("ota/success-due-at-12h", o.due(512 * H, 1_800_000_000 + 12 * 3600) is True))
# 6) OTA：补跑失败 → 5 分钟短重试，且不烧 12 小时额度
o2 = Ota(); o2.settle(600 * H, 1_800_000_000, "failed")
results.append(("ota/fail-retry-5min", o2.due(600 * H + 5 * 60 * 1000000, 1_800_000_000) is True))
results.append(("ota/fail-keeps-credit", o2.last_attempt == 0))

bad = [n for n, ok in results if not ok]
for n, ok in results: print(("PASS " if ok else "FAIL ") + n)
print("summary: %d/%d passed" % (len(results) - len(bad), len(results)))
raise SystemExit(1 if bad else 0)
