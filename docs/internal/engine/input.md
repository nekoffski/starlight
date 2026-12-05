# Input

## Held state and transitions

Window queries read native SDL state with per-window focus checks. Keyboard
queries report physical keys. Mouse queries use mouse focus. A press and release
between polls can leave the held state false. Typed transition events preserve
the individual notifications, including repeat flags and event-time modifiers
where applicable.
[Window interface](../../../src/engine/starlight/window/Window.hh) ·
[SDL adapter](../../../src/engine/starlight/platform/sdl/SDLWindow.cpp)

## Event routing

One SDL poll drains the shared queue. The window associated with each event
identifies its Starlight owner, so another window can perform the poll. The SDL
quit notification is posted through the polling window's bus.
[`SDLWindowBase::pollEvents()`](../../../src/engine/starlight/platform/sdl/SDLWindow.cpp)

Dispatch takes a snapshot of queued events, groups them by type, and holds the
handler mutex while calling subscribers. Posts from a callback go into the next
dispatch. A window close callback records intent so teardown can run after the
pump, when subscriptions can be removed safely.
[Event broker](../../../src/engine/starlight/event/details/EventBroker.cpp) ·
[Application tests](../../../src/engine/tests/app/Application.test.cpp) ·
[Input routing tests](../../../src/engine/tests/window/Window.test.cpp)
