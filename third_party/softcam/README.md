# ON Webcam filter (vendored Softcam)

`src/` is an unmodified copy of [tshino/softcam](https://github.com/tshino/softcam)
(MIT, see `LICENSE`) except for two renames, so the device ON ships does not
collide with a separately installed Softcam:

| File | Change |
| --- | --- |
| `src/softcam/softcam.cpp` | `FILTER_NAME` is `L"ON Webcam"` (the name camera apps list). |
| `src/softcamcore/FrameBuffer.cpp` | shared memory and mutex are `ON Webcam/SharedMemory` and `ON Webcam/NamedMutex`. |

The filter is compiled in CI with MSVC (`softcam.vcxproj`, x64 Release) because
its DirectShow base classes need the Windows SDK; the CMake/mingw build of the
rest of ON cannot produce it. The resulting `softcam.dll` is shipped as
`on_webcam.dll` next to the executables.

Registration is done by `apps/virtualcam` at start-up through
`HKCU\Software\Classes` (in-process server + video input device category), which
needs no administrator rights and no installer. The filter itself is never
linked: the feeder only writes the sender shared-memory block.

The pin/watchdog logic is Softcam's own (MIT), including the 2-second watchdog
that reports "no sender" when frames stop.
