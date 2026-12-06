# 2. Window input and events

Window input exposes two views of the same device. Held-state queries read
the native state now. Event notifications preserve transitions and their
payload, including which window and modifiers were present.

## 2.1 Poll and route

One live SDL window drains the shared SDL queue. For a window event, the adapter
finds the owner from the native window and posts to that owner's injected bus.
An SDL quit event is posted through the polling window's bus as a separate
application-wide notification. A window close event identifies one window and
leaves the close decision with the host.

<figure>
  <img src="../figures/input-sequence.svg" alt="UML sequence diagram. The host calls Application pump, which updates assets, then polls SDL. The SDL adapter posts each translated event to an event bus. After polling, Application dispatches the broker snapshot. The host can close the window after pump returns.">
  <figcaption><strong>Figure 2.1</strong> One successful pump for a close event on the polling window. Posting reaches the broker through <code>EventBus</code> and dispatch reaches it through <code>EventSystem</code>. The host can close the window after the callback and pump return.</figcaption>
</figure>

[Application pump](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/app/Application.cpp) ·
[SDL adapter](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/platform/sdl/SDLWindow.cpp)

<section class="page-start">

## 2.2 Observe the right kind of state

| Need | Source |
| --- | --- |
| Move while a key or button is held | Query `isPressed`. Keyboard and mouse use their respective window focus checks. |
| Respond once to a press or release | Subscribe to typed transitions. A key press includes a repeat flag. |
| Read Shift or Ctrl at the time of a press | Read the modifiers in the event payload. |
| Size the render view | Read `drawableSize()` in pixels. |

`mousePosition()` reads window-relative coordinates while the window has mouse
focus and returns zero otherwise.

Keys identify physical positions. A press and release between pumps can both
be delivered even when the held-state query is false. Posting a synthetic
event exercises dispatch without updating SDL's physical device state.

[Window interface](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/window/Window.hh) ·
[Short-tap and focus tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/window/Window.test.cpp)

## 2.3 Dispatch and close

The broker swaps out the queued events before dispatch. It groups delivery by
type, so a handler that needs event-time data reads the payload. Events posted
by a callback enter the next dispatch. Subscription changes share the handler
mutex with dispatch.

Opening and closing an application window are main-thread operations.
`Application::closeWindow()` rejects calls during its pump. After the pump it
retires the renderer target before releasing the window. Each SDL window owns
its own video subsystem reference, so releasing one does not end SDL video
while another reference is live.

[Event broker](https://github.com/nekoffski/starlight/blob/main/src/engine/starlight/event/details/EventBroker.cpp) ·
[Dispatch tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/event/EventSystem.test.cpp) ·
[Close tests](https://github.com/nekoffski/starlight/blob/main/src/engine/tests/app/Application.test.cpp)

</section>
