# NFR-21 / TC-A10 continuity on the Android TV emulator: 30 minutes of live playback, no viewer action
`scripts/continuity.py` 22:21-22:51 (host sleep inhibited): content advanced 1797 s, 178 position samples all increasing, 0 stalls (> 3 s gap), 0 crashes,
no state other than Live after the first presentation, 59 playlist-cycle boundaries (30 s cycle) and about 179 programme boundaries crossed.
The first evaluation reported "fail" only because the start-up `idle` state before the first tune was counted as unexpected; the script was corrected and the same raw data re-evaluated
(both results are kept in continuity.json: passOriginalScript=false, pass=true). During the run the head-end was also probed briefly by two scripts (RTSP probe, PSI capture), which did not cause any stall.
Limits: short synthetic programmes (30 s cycle) instead of long content; loopback network; presentation evidence is the native position stream, not an external capture.
