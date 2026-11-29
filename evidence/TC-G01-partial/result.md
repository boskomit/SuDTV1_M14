# TC-G01 (partial) — actual observations, not a full PASS

```
fingerprint: google/sdk_google_atv_x86/emulator_x86_arm:16/BT2A.260319.001/15058170:user/dev-keys
abi: x86  sdk: 36
feature:android.software.leanback
feature:android.software.leanback_only
feature:android.software.live_tv
    rs.m14.iptv/.IptvInputService: info: TvInputInfo{id=rs.m14.iptv/.IptvInputService, pkg=rs.m14.iptv, service=rs.m14.iptv.IptvInputService}; state: 0
```

- Non-root APK installs; TvInputService registered with TvInputManager (state 0 = connected).
- JNI library (built from the shared C++ core) loads in LiveActivity; log: core ok crc=e8f95e7d.
- Not yet: channel publication, tune through TvView, surface playback, keyboard controls.
- Image is API 36 x86 (32-bit) AVD, not the API 28 x86_64 candidate of TR-02; only TV image offered by sdkmanager.
