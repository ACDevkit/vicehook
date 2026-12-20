# The phone's screen

How `phoneScreenShow` draws on the in-game phone. Found on build 1.0.2.1 under larp. It does not change any game data.

## What the screen is

The phone's screen is a 512 x 1024 render target named `le_screen_b_smartphone_01a`, format 29 (R8G8B8A8_UNORM_SRGB). The game's UI draws into it each frame, and the phone model samples it later in the same frame. So a picture drawn at Present is too late.

## How the game moves it

It uses enhanced barriers (`ID3D12GraphicsCommandList7::Barrier`, vtable slot 80). The old `ResourceBarrier` (slot 26) never touches it.

Once a frame, in one command list, the target goes from sync 0x40 to 0x1200, access 8 to 0x880, and layout 2 (render target) to 1 (generic read). About 5 ms later, in another list, it goes back.

The engine records lists a frame or more before it submits them. So a mark on a list has to expire by age (8 Presents), not at each Present.

## What ViceHook does

1. It makes a throwaway WARP device and reads the real device's `CreateRenderTargetView` (slot 20) and the list's `Barrier` (slot 80) from the vtables, then hooks them.
2. `CreateRenderTargetView` finds the one 512 x 1024 RGBA8 target.
3. The `Barrier` hook remembers the list that takes that target out of the render target layout.
4. When that list is submitted (`ExecuteCommandLists`), a list of ours goes in right after it. It moves the target from the layout the game left it in to render target, draws one full-screen triangle with a pixel shader, and moves it back. The game's own lists are never touched.
5. The blend is ONE / INV_SRC_ALPHA, so the picture is premultiplied. The shader does the sRGB decode.

The picture is a recorded layer. overlay.cpp paints it with Direct2D into a 512 x 1024 bitmap, and the draw list copies that in. Recording the layer again changes the screen a few ms later.

`phoneScreenOpen()` is true when the game's pass was seen to end in the last 700 ms.

## What did not work

- Drawing with Direct2D through D3D11On12 on the game's own device. It crashed homePC's game (larp: "host GPU device removed"). It is gone.
- A vertex shader with an `out` parameter made `CreateGraphicsPipelineState` fail with E_INVALIDARG (0x80070057). A plain struct return works.

## Checked

- `phonescreen` part of ViceHookTest on this PC: a banner, text, a half-clear box and a bar on the phone's screen, then taken off. shotcheck compares the colours.
- homePC `b14draw` and `pipetest`: no crash.
- `vh-luatest` has a Lua check for `vh.phone`.
