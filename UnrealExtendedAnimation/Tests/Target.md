# Trial target

Test UE 5.6.1 CL 44394996 on Win64 Development, D3D12 SM6, Ryzen 7 9800X3D and GeForce RTX 5070 Ti (16 GB, 617.14). Use 1920 × 1080, 100% resolution, no frame generation or dynamic resolution, no VSync. Test depth, opaque and masked base, velocity and conventional directional shadows. Test split and capture views separately.

These are acceptance limits, not measurements. Expect 60 Hz with p95 ≤ 16.67 ms, p99 ≤ 20 ms, maximum ≤ 33.34 ms, at most two consecutive overruns and recovery within 50 ms. Reserve 2 ms game thread, 2 ms render thread, 4 ms GPU, 8 MiB uploads per frame and 512 MiB peak resident animation storage. Pose age ≤ 16.67 ms during contact and ≤ 50 ms on approved distant loops. Permit 0.5 cm and 1° at contacts, 1 px silhouette and velocity error and zero discrete event discrepancies or stale reads. Two warm runs must agree within 5% at p95 and have identical event traces.

Seed 24017. Sample a 60 Hz loop, reach and cancel at 449/450/451 ms. Cut from the frontal view to the opposite side at frame 120, then teleport at 180. Compare the same command stream with standard skeletal playback and with direct and shared playback. Report cold and warm results separately. Record missing evidence explicitly. A CPU-only run cannot qualify rendering.

## Measured device scope

The [whole-frame measurements](Evidence/FrameTiming/README.md), [earlier playback trial](Evidence/Playback/README.md), [adoption checks](Evidence/Adoption/README.md) and [first December 22 trial](Evidence/CurrentHardware/README.md) use Win64 Shipping at the same resolution and numerical limits. They cover the single-camera exact fixture only. The latest trial records the desktop load without an idle interval. Both warm launches first render 240 initial views per method. Their timed windows and absolute limits stay unchanged. Development, higher counts, other drivers and production characters do not inherit its result. Use the GBuffer coverage boundary to check geometric silhouette and the decoded velocity texture for pixel displacement. Keep the lit screenshot comparison as an independent appearance diagnostic.
