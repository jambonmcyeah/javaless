# Full SDL3 port contract

This document defines the SDK scope needed for a **full native SDL3 backend on
Android 17**. It is an implementation and acceptance contract, not a claim that
the port already exists. A working surface, touch input, or a compiling SDL
library alone does not satisfy it.

## Upstream baseline

The audit uses the official SDL **3.4.22** release, published December 1, 2026:

- Tag: [`release-3.4.22`](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.22).
- Commit: [`4efb4a0d95e8187a77f2574d197e6843e483c5bf`](https://github.com/libsdl-org/SDL/tree/4efb4a0d95e8187a77f2574d197e6843e483c5bf).
- [Source archive](https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz):
  15,668,511 bytes; SHA-256
  `60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427`.

The source archive was downloaded and its checksum verified during this audit.
The tag was independently resolved with `git ls-remote`. References below are
pinned to the commit, so a later upstream change cannot silently change the
definition of parity. Updating SDL requires reviewing the native backend, Java
bridge, platform API additions, and acceptance matrix together.

The scope covers all SDL facilities supported by that Android backend and the
portable SDL subsystems that depend on them. It does not promise capabilities
which the upstream Android backend itself rejects. For example, its window
backend permits one application window, its file dialog backend rejects folder
selection, and its filesystem backend does not implement user-folder discovery.
Those are documented platform limits, not permission to disable working upstream
features. See the pinned [window][window], [dialog][dialog], and
[filesystem][filesystem] implementations.

## SDK shape and platform boundaries

The public SDK uses familiar Android domains with C++26 semantics: `app` for
application and lifecycle; `content` for permissions, intents, assets and content
URIs; `view` for windows, input and text input; `graphics` for surfaces;
`media` for audio and camera; `hardware` for controllers, sensors, HID and
vibration; and `os` for dispatch, descriptors, clocks and system information.
These are responsibility boundaries, not a request to reproduce Java inheritance
or every Android framework class.

**Wrap existing public NDK APIs in C++ first.** Reusable NDK implementations
belong in `src/platform/ndk/`; public wrappers belong in
`include/javaless/backend/ndk/`. They provide ownership and error handling around the
existing APIs, rather than reimplementing their Binder protocols. Version-neutral
SDK domains compose these wrappers. Android 17 private Binder transactions,
Parcel layouts, input-channel transport and private platform symbols belong in
`src/platform/android17/`. A future Android backend reuses the same NDK wrappers
and public SDK contracts.

Candidate NDK foundations include AAudio, ASensorManager, ACameraManager,
AImageReader, ANativeWindow, AHardwareBuffer, ASurfaceControl, ALooper, EGL and
Vulkan. Availability of a function does not establish that a usable object can
be constructed after `execve`: the backend must prove both. In particular,
`ANativeWindow_fromSurface` and `AAssetManager_fromJava` require live Java
objects; carrying their pre-exec pointer values into the new image is invalid.
Window creation needs a working native producer/consumer integration. Asset
access needs a supported native acquisition path or an APK-backed implementation
using paths/file descriptors and a suitable existing archive library. The
current hardware-buffer drawing demo does not establish an EGL/Vulkan-capable
`ANativeWindow`.

Public `AInputEvent`/`AInputQueue` accessors should be wrapped when the backend
actually owns an NDK input queue. They cannot reinterpret an Android framework
input-channel socket packet as an `AInputEvent`; that private transport needs
its own versioned decoder before conversion to SDK input events.

Use framework Binder adapters only for functionality unavailable through a
usable public native API: activity/window integration, IME, permission UI,
content providers, clipboard, some device discovery/control, and related
services. Discover their device-specific contracts before exec and validate them
in the Android backend. Framework discovery must not expose transaction numbers,
Parcel offsets, DEX instructions or manufacturer conditionals to SDK consumers.

Stable NDK handles remain ordinary runtime dependencies. AOSP DEX and LLVM belong to
the pre-exec discovery/compiler path; neither becomes a post-exec interpreter,
compiler service, or JNI substitute. The SDK and its SDL backend are C++26; SDL's
existing portable C implementation need not be rewritten in C++.

## Current implementation and next work

The original acceptance matrix below retains its explicitly identified
experimental baseline. The following source audit is newer: it covers the
owned/view API and shared contracts at
[`95f9d1c`](https://github.com/jambonmcyeah/javaless/tree/95f9d1c33e719d06099b4c1d79e4fdcfad212826),
plus the static application frontend described in [ACTIVITY.md](ACTIVITY.md).
It records implementation work, not completed SDL or device acceptance.

| Slice | Implemented mechanism | Remaining acceptance gap |
| --- | --- | --- |
| Ownership and selected components | `owned<T>`, copied reference views, closed factory codes, associated exported values, and per-component concepts | Every newly added subsystem still needs a usable backend and failure/lifetime tests; a concept or capability name supplies no service implementation. |
| Parcel | Shared NDK Parcel owner/view, reader and writer, plus Android-specific wire/reader integration | Schema coverage and host fixtures do not establish service behavior, permissions, or OEM runtime compatibility. |
| Hardware buffers | Native allocation, CPU RGBA mapping, release fences and typed frontend views | A submitted hardware buffer is not a producer `ANativeWindow`, an EGL surface, or a Vulkan swapchain. |
| Application frontend | Static Context/Window views, provider-typed application callbacks, lifecycle sequencing and a borrowed RGBA frame descriptor | The integration must supply the selected component, keep its state alive and preserve thread affinity, wakeups and teardown. Host tests do not prove Android lifecycle acceptance. |
| Input | Existing framework transport exposes selected key fields and first-pointer motion | Complete pointer IDs/history, device identity, scancodes/modifiers, mouse/pen/buttons/scroll, capture policy and IME remain required. |
| Device and service APIs | No complete SDL-facing audio, sensor, camera, controller/HID, storage/provider, clipboard or permission implementation is established by this audit baseline | Implement the real native operations, service policy, asynchronous results and teardown behavior for each matrix row. Separate feature branches may develop these without changing this baseline's status. |
| SDL integration | The upstream source and full acceptance scope are pinned | There is no SDL backend target or passing SDL conformance run in this audit. |

The next coherent waves are:

1. Complete the selected application component and runtime integration. Preserve
   ordered lifecycle, failure propagation, deferred redraws, a wakeable event
   loop, and state lifetime through destruction. The static frontend is part of
   this wave; it does not add a rendering engine.
2. Establish a real native-window producer path and complete input delivery.
   Exercise EGL/Vulkan creation, resize and loss with that window. Deliver all
   motion pointers and devices before claiming SDL input parity; IME needs a
   separate framework-service contract.
3. Implement usable public-NDK device slices, starting with audio, sensors and
   camera, together with their permission, routing, cancellation and callback
   requirements. Reuse those operations in the SDL integration.
4. Add the remaining framework-service slices: text input, providers/dialogs,
   clipboard, permissions, controllers/HID/haptics and system metadata. Use
   generated/discovered contracts only where public native APIs are insufficient.
5. Build the pinned SDL backend and collect the per-row device evidence below.
   Do not count a framework JAR, host fake, successful compilation or APK
   packaging as a completed device behavior.

## Java interoperability boundary

SDL's stock Android implementation uses `SDLActivity`, other Java helper classes,
and JNI throughout its platform bridge. This port replaces those bridges with
native SDK operations and callbacks; linking stock `SDL_android.c` unchanged
would retain the dependency we are removing. The [core bridge][core],
[SDLActivity][activity], [controller manager][controllers] and [HID manager][hidmanager]
make that dependency explicit.

Three Android-specific escape hatches cannot preserve their Java semantics in a
process with no JVM:

| SDL API | Required behavior in this backend |
| --- | --- |
| `SDL_GetAndroidJNIEnv` | Return null with a clear unsupported error; never fabricate a `JNIEnv`. |
| `SDL_GetAndroidActivity` | Return null with a clear unsupported error; a native activity token is not a `jobject`. |
| `SDL_SendAndroidMessage` | Reject Java `SDLActivity.onUnhandledMessage` dispatch explicitly. A separate native extension API may provide application messaging, but must not masquerade as that Java hook. |

These limitations follow from the APIs' documented contracts:
[JNI environment](https://wiki.libsdl.org/SDL3/SDL_GetAndroidJNIEnv),
[Activity object](https://wiki.libsdl.org/SDL3/SDL_GetAndroidActivity), and
[Java message hook](https://wiki.libsdl.org/SDL3/SDL_SendAndroidMessage).
Applications using Java integrations need a native replacement for that
integration. This boundary does not reduce the required SDL audio, graphics,
input, camera, storage, sensor, or other native subsystem coverage.

## Required coverage and acceptance matrix

Status describes the pre-SDK experimental baseline at
[`98fc3bb`](https://github.com/jambonmcyeah/javaless/tree/98fc3bb52b7d04eaa93e31b45e269f5821974532).
“Partial” means some low-level mechanism exists; it does not certify the SDK or
SDL integration. “Required” means no implementation is established by that
baseline. Newly added declarations or capability enums alone do not change a
row's implementation status.

| Domain and minimum SDK contract | Baseline | Acceptance evidence required | Pinned SDL evidence |
| --- | --- | --- | --- |
| **Application and lifecycle:** launch arguments, activity state, focus, pause/resume, stop/destroy, Back, low memory, recreation, ordered dispatch and wakeups | Partial: framework attachment, selected lifecycle transactions and Back | Correct SDL foreground/background/termination events; repeated background/resume, lock/unlock, rotation and surface replacement; no callback after teardown, deadlock or duplicate main thread | [Core][core], [events][events], [Activity][activity] |
| **Window and display:** owned native window/surface, size and pixel density, refresh rate, natural/current orientation, fullscreen, title, resizability, minimize, insets/safe area, theme, screen-saver policy | Partial: one WindowManager session and hardware-buffer surface demo | Real `ANativeWindow` usable by SDL, resize and orientation updates, cutout/system-bar/IME insets, title/fullscreen/minimize, keep-screen-on lifecycle | [Window][window], [video][video], [surface][surface] |
| **Rendering:** buffer lifetime and fences; EGL/OpenGL ES and Vulkan surface integration; context/surface loss handling | Partial: software-written hardware buffer; no SDL rendering backend | Software renderer, GLES renderer, Vulkan surface and SDL GPU path where supported; correct swap/resize/background recovery, explicit unsupported results for unavailable GPU features | [EGL][egl], [Vulkan][vulkan], [events][events] |
| **Keyboard:** device identity, Android key/scancode mapping, modifiers, repeat, press/release and focus handling | Partial: key transport fields | Physical keyboard, layout/modifier combinations, repeat, focus loss and Back; no stuck keys or duplicate text events | [Keyboard][keyboard], [core][core] |
| **Touch and gestures:** all pointer IDs, coordinates, pressure, cancellation, device enumeration and pinch events | Partial: motion transport exposes only first-pointer coordinates | Multi-finger interaction, pointer reordering, cancellation, rotation transforms, touch-device hotplug and pinch begin/update/end | [Touch][touch], [surface][surface], [core][core] |
| **Mouse and pen:** absolute/relative motion, scroll, buttons, capture, custom/system cursors, pen tool identity, pressure and eraser/buttons | Partial: transport recognizes capture; full device data/control absent | USB/Bluetooth mouse, capture acquire/loss, relative mode, cursor ownership, hover/stylus/eraser and hotplug, matching upstream supported pen fields | [Mouse][mouse], [pen][pen], [surface][surface] |
| **IME/text input:** input context, text/selection/composition state, commit/delete, keyboard visibility, input type and rectangle, Unicode-safe delivery | Required | Real software keyboards, composing text and non-Latin input, emoji, deletion, multiline/return behavior, show/hide and rectangle/inset updates; physical text input must not double-deliver | [InputConnection][ime], [Keyboard][keyboard], [Activity][activity] |
| **Audio playback and capture:** RAII AAudio streams, formats/buffers, start/stop, callback lifetime, device discovery/routing, unplug/reconnect, thread setup and permission results | Required | Playback plus recording; denied/granted microphone permission; device disconnect/reopen and background policy; include upstream audio hotplug hooks even where its default build disables multi-device mode | [AAudio][aaudio], [OpenSL ES][opensles], [audio manager][audiomanager] |
| **Camera:** NDK camera enumeration, permission, capture session and image ownership, timestamps/formats, orientation and loss callbacks | Required | SDL camera enumeration and capture on front/back devices where present; deny then grant; close while frames pending; rotate and background; unplug/external-camera behavior when supported | [Camera][camera] |
| **Gamepads/joysticks:** enumeration/hotplug, descriptor/GUID data, buttons, axes and hats, LEDs, controller sensors, rumble | Required | USB and Bluetooth controllers, remapping, removal during activity, analog ranges/deadzones, dual-motor rumble, supported LED/sensor operations; unsupported capabilities reported accurately | [Joystick][joystick], [controller manager][controllers] |
| **Haptics:** device enumeration, capability reporting, timed vibration/rumble, cancellation and lifetime | Required | Phone/controller vibration where present; stop/close/background behavior; match upstream supported effects rather than claiming unsupported force-feedback effects | [Haptic][haptic], [controller manager][controllers] |
| **HID:** USB permission/access and interface lifetime, descriptors, report I/O, async arrival/removal/open results; BLE Steam Controller transport supported upstream | Required | Enumeration, permission denial/grant, feature/input/output reports, unplug while blocked, reconnect, Bluetooth permission and GATT report flow; ordinary sandboxed application privileges | [Native HID][hid], [HID manager][hidmanager], [USB][usb], [BLE][ble] |
| **Sensors:** owned NDK manager/queue, sensor identity and type, sample rate, monotonic timestamps, pause/close | Required | SDL accelerometer/gyroscope data and timestamps where sensors exist; orientation semantics, rate selection, lifecycle and shutdown without callback races | [Sensors][sensors], [surface][surface] |
| **Assets and filesystem:** APK/split asset lookup and enumeration, compressed/uncompressed streams, seek/size, private/cache/external paths, storage state | Required | SDL file/stream and path APIs against packaged assets and private files, empty directories/files, large offsets, read-only errors, split assets, scoped storage; no stale pre-exec object pointers | [Core asset/path implementation][core], [filesystem][filesystem], [POSIX operations][fsops], [IO streams][iostream] |
| **Content URIs and file dialogs:** provider-backed descriptors, access grants, activity result routing, open/save/multiple selections, filters, cancellation | Required | Open/save through real providers, canceled and denied requests, callback exactly once, descriptor lifetime, returned URI reads/writes; folder-picker rejection may match upstream | [Dialog][dialog], [Activity][activity], [IO streams][iostream] |
| **Clipboard:** text get/set/presence and change notifications subject to platform policy | Required | Copy/paste Unicode and empty text; focus changes; external clipboard updates; no fake success on access denial | [Clipboard][clipboard], [core][core] |
| **Permissions and external actions:** typed async permission results, intent/URL launch, toast, message box, incoming drop/open data | Required | Grant/deny/already-granted/revoked cases; URL handler missing; message-box result/cancel; file drop/open delivers correct URI data; no blocking Binder callback waiting for UI completion | [Permission contract](https://wiki.libsdl.org/SDL3/SDL_RequestAndroidPermission), [core][core], [URL][url], [message box][messagebox] |
| **System/environment:** package and API level, locale list/change, power/battery, form-factor hints, theme change, manifest environment options | Required, except bootstrap captures selected package/platform data | Locale order and change event, valid unknown battery values, supported device classification, dark/light event, environment propagation and storage identity | [Locale][locale], [power][power], [core][core], [Activity][activity] |
| **Portable SDL facilities:** threads, synchronization, time, dynamic loading, CPU information, streams/storage, renderer, GPU and the SDL public API configuration | Existing OS primitives only; no SDL integration | Build and run the pinned SDL tests for enabled subsystems through the new backend; no accidental JNI or stock SDLActivity dependency in packaging/linking | [SDL source tree](https://github.com/libsdl-org/SDL/tree/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src), [Android integration guide](https://wiki.libsdl.org/SDL3/README-android) |

AAudio is the natural Android 17 implementation; duplicating the older OpenSL
ES implementation is not required merely to reproduce an internal upstream
fallback. Playback, capture and failure behavior remain required. Likewise,
native sensors and camera already have substantial NDK implementations in SDL;
port those integrations and replace their remaining Java-dependent policy and
orientation hooks instead of rewriting the media stack.

## Public contract rules

- Resource ownership is explicit. SDK resource objects are copied reference
  views; `owned<View>` holds cleanup responsibility and calls `release()`.
  Factories return owned views, borrowing does not extend lifetimes, and explicit
  detach transfers cleanup responsibility. Owning copy is available only through
  a view's deliberate copy hooks; fallible duplication returns `expected`.
  See [OWNERSHIP.md](OWNERSHIP.md).
- Use `std::expected<T, Error>` for fallible synchronous operations and typed
  outcomes for asynchronous operations. Unsupported, permission denied,
  disconnected, canceled and malformed framework data are different outcomes.
  Capability discovery must reflect the running device, not just compiled code.
- Events carry stable device/pointer identities, owned data and explicit clock
  units. SDK event types contain no raw Parcel fields or borrowed Binder-thread
  memory. Input acknowledgement remains the platform adapter's responsibility.
- Declare callback execution context and thread-affine operations. Binder and
  NDK callbacks enqueue owned events without invoking arbitrary application code
  under transport locks. Dispatch must wake on stop, destruction and cancellation.
- Accepted asynchronous operations complete once; failed submission does not
  create a pending callback. Permission, dialog and device-open state machines
  must tolerate result/destruction races. Match SDL's documented callback rules
  at the SDL adapter boundary.
- Shutdown ordering must stop producers, cancel pending work, release resources
  and prevent use-after-free. Audio and camera callbacks need particular care;
  they cannot block indefinitely on the application event loop.
- Application code can use familiar service concepts without receiving a raw
  Binder endpoint or an API-level switch. Android 17 differences and verified
  device profiles remain implementation details.

## Delivery gates

1. **SDK foundation:** C++26 public types, errors, ownership and dispatch; clean
   separation of shared NDK wrappers and Android 17 framework adapters; executable
   contract checks. Headers and architecture alone are this gate, not a full port.
2. **Window and input integration:** a usable native window, lifecycle recovery,
   complete pointer/key/mouse/pen transport and IME. Demonstrate SDL rendering and
   input tests, including context loss and real text composition.
3. **Device and service coverage:** audio/capture, camera, controllers/HID/haptics,
   sensors, storage/providers/dialogs, clipboard and system services. Each matrix
   row needs behavior and failure-path evidence on applicable hardware.
4. **Full backend gate:** build the pinned SDL release against the SDK; package
   examples/tests without application Java or post-exec JNI; publish a per-row
   conformance report identifying device, build fingerprint, APK commit and test
   result. Physical features absent on a device are marked not present and tested
   on a suitable device, not counted as passed by a stub.
5. **Android 17 portability gate:** exercise generated framework contracts on
   independent OEM framework fixtures and run live tests on multiple Android 17
   devices/implementations. Rejected schemas fail before unsafe decoding with a
   useful diagnostic. A framework fixture proves parsing coverage, not permission,
   SELinux, service, graphics-driver or full-device compatibility.

CI should enforce C++26 and dependency boundaries, compile both supported ABIs,
run host contract/transport tests, build the SDL backend and publish APKs and
conformance artifacts tied to commits. Heavy builds belong in Bazel/CI with cache
reuse; a successful APK build is not a substitute for device acceptance. Until
the final gates pass, describe the project as an SDK under development with an
explicit full SDL3 target.

[core]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/core/android/SDL_android.c
[activity]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLActivity.java
[window]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidwindow.c
[video]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidvideo.c
[surface]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLSurface.java
[events]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidevents.c
[egl]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidgl.c
[vulkan]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidvulkan.c
[keyboard]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidkeyboard.c
[touch]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidtouch.c
[mouse]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidmouse.c
[pen]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidpen.c
[ime]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLInputConnection.java
[aaudio]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/audio/aaudio/SDL_aaudio.c
[opensles]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/audio/openslES/SDL_openslES.c
[audiomanager]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLAudioManager.java
[camera]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/camera/android/SDL_camera_android.c
[joystick]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/joystick/android/SDL_sysjoystick.c
[controllers]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLControllerManager.java
[haptic]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/haptic/android/SDL_syshaptic.c
[hid]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/hidapi/android/hid.cpp
[hidmanager]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/HIDDeviceManager.java
[usb]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/HIDDeviceUSB.java
[ble]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/HIDDeviceBLESteamController.java
[sensors]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/sensor/android/SDL_androidsensor.c
[filesystem]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/filesystem/android/SDL_sysfilesystem.c
[fsops]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/filesystem/posix/SDL_sysfsops.c
[iostream]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/io/SDL_iostream.c
[dialog]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/dialog/android/SDL_androiddialog.c
[clipboard]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidclipboard.c
[url]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/misc/android/SDL_sysurl.c
[messagebox]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidmessagebox.c
[locale]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/locale/android/SDL_syslocale.c
[power]: https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/power/android/SDL_syspower.c
