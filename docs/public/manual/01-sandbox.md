# 1. Run the sandbox

Start the lantern demo on macOS, then follow the loop that keeps its window
responsive and submits each frame.

## 1.1 Build the demo

Install Python 3, Conan 2, CMake 3.25 or newer, and Xcode 16.3 or newer.
Put `slangc` on your path and install the Xcode Metal Toolchain. Run the
following from the repository root.

```sh
git submodule update --init --remote external/kcore
make bootstrap
make build-debug
bash bin/compile_shaders.sh assets/shaders
./build/Debug/src/sandbox/starlight-sandbox
```

`make bootstrap` records the compiler in a local profile. Repeat it after
changing compilers or running `make clean`. Recompile the shaders when their
sources change. See the [build instructions](https://github.com/nekoffski/starlight/blob/main/README.md)
for compiler selection and Metal Toolchain setup.

## 1.2 Try the lantern controls

The default demo shows a trail marker and a movable lantern. The lantern's
emissive lens stays bright even when its point light is detached. Use these
controls to see the effects separately.

| Key | What to look for |
| --- | --- |
| **B** | Toggle bloom. The halo changes at the same HDR exposure. |
| **L** | Detach or reattach the point light. Watch nearby surfaces while the lens stays emissive. |
| **Space** | Move the lantern to the other side. |
| **WASD** | Orbit the camera. |
| **Q / E** | Move the camera away from or toward the center. |
| **Esc** | Close the demo. |

The [lantern demo](https://github.com/nekoffski/starlight/blob/main/src/sandbox/demo/ModelImportDemo.cpp)
binds those controls. To compare direct and tone-mapped output, launch the same
binary with `material` and press **H**. Look at the bright end of the ramp.
It clips at white in direct output and retains a gradient with tone mapping.

<section class="page-start">

## 1.3 Follow the host loop

`Application::openWindow()` gives the host a window and its render target.
Once the demo has loaded its assets, the host repeats three steps on the main
thread. [DemoRunner](https://github.com/nekoffski/starlight/blob/main/src/sandbox/DemoRunner.hh)

1. **Pump.** `app.pump(window)` makes completed asset uploads usable, polls SDL,
   then dispatches events. The close callback sets the loop's exit flag.
2. **Update.** The demo reads held input and advances the camera or scene
   using elapsed time.
3. **Draw.** The demo passes its scene and camera to `Application::draw()`.
   The application builds a request using the drawable size in pixels.

Read held input for movement. Use transition events for actions that should
fire on a press. If you close a window explicitly, call `closeWindow()` after
the pump returns so the renderer can retire the target before the host drops
the window. [Application](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/app/Application.cpp)

## 1.4 Handle the draw outcome

| Outcome | What the host can do |
| --- | --- |
| `accepted` | Continue the loop. The renderer accepted the frame for later recording. |
| `zeroDrawableSize` | Skip drawing until the window has a drawable extent. |
| `queueFull` | Pace the loop and try again. The sandbox pauses for 50 ms. |
| Error result | Report the error. The sandbox logs draw failures and exits. |

The [application interface](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/app/Application.hh)
defines these outcomes. The Architecture book follows the accepted request
through recording and GPU completion.

</section>
