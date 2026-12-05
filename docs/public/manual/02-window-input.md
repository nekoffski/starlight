# 2. Window input

Read held input to move a camera or object. Use event notifications for actions
that should happen once on a press, release, scroll, or close request.

## 2.1 Read held state

After `Application::pump(window)` succeeds, ask the window for its current
state. Keys identify physical positions on the keyboard. Use the event
modifiers when a command depends on Shift or Ctrl at the time of a press.

| Query | What it returns |
| --- | --- |
| `isPressed(Key)` | Held state when the window has keyboard focus. |
| `isPressed(MouseButton)` | Held state when the window has mouse focus. |
| `isFocused()` | Keyboard focus. |
| `mousePosition()` | Window-relative position, or zero without mouse focus. |
| `drawableSize()` | Size in pixels for rendering and camera aspect. |

A quick tap can start and end between polls. The held state may be false
even though the event bus delivers both transitions. A key press includes a
repeat flag. The sandbox ignores repeats when Escape requests exit.
[Input types](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/window/WindowEvents.hh)

## 2.2 Route events to a window

Window events carry a window ID. Check it when a subscription shares an event
system with other windows. The SDL adapter drains the native queue through
one live window and routes each window event to its owner. An application quit
is a separate notification.
Each SDL window holds its own video subsystem reference. Closing one preserves
other live windows and external SDL subsystem references.

Dispatch groups events by type. Use the values carried by each event when
you need event-time data. A query inside a callback reads the current native
state. Events posted during dispatch arrive on the next dispatch.
[SDL routing](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/platform/sdl/SDLWindow.cpp) ·
[Event dispatch](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/event/details/EventBroker.cpp)

## 2.3 Close after dispatch

Record a close request in its callback. After the pump returns, stop the loop
or call `Application::closeWindow()` if the host should keep running. Explicit
close retires the render target before releasing the window. Keep window
operations on the main thread. The application opens one render window at a
time through this interface.
[Application](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/app/Application.cpp)
