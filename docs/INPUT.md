# Local players and changing controls

In **Project Settings → Input** add actions as usual. **Players and Rebinding** opens the detailed settings. The
same fields can be set with `Project.Set`. For example, two players with separate keyboard keys, an identical
default pad layout and a restriction on what players can bind:

```json
{
  "Values": {
    "Input.Players": 2,
    "Input.Actions": [
      {
        "Name": "Hit",
        "Bindings": [
          {"Control": "U", "Player": 1, "Id": "KeyOne"},
          {"Control": "Keypad4", "Player": 2, "Id": "KeyTwo"},
          {"Control": "GamepadWest", "Id": "Pad"}
        ],
        "Rules": {
          "BlockedCategories": ["GamepadDPad", "GamepadStickAxis"],
          "BlockedControls": ["GamepadStart"]
        }
      }
    ]
  }
}
```

## Devices and assignments

- Local players run from 1 to `Input.Players` (default 1, maximum 16). `Input.WasPressed("Hit")` queries player
  1. `Input.WasPressed("Hit", 2)` queries the second local player. A client playing the second fighter in a network
  match can still use local player 1. Record the resolved actions for each simulation step before sending or replaying them.
- `Input.Devices()` lists the keyboard (1), mouse (2) and connected GLFW gamepads (3 onwards). `Player` is the
  assignment, 0 for an unassigned gamepad or shared keyboard. The mouse belongs to player 1. `SharedKeyboard`
  defaults to true. Binding `Player` 0 applies to every player; use individual numbers for a split keyboard.
- `Assignment` defaults to `Automatic`: the next gamepad goes to the first player without one. `Manual` leaves
  controllers free for `Input.AssignDevice(device, player)`. `Join` uses `JoinButton` (default `GamepadStart`) to
  claim the first free player. The press that joins is consumed. Assigning to 0 frees the pad. Several pads can
  be assigned to one player. Unplugging releases that device's controls. IDs are connection slots; two identical
  controllers can have the same GUID. Recheck the list after a disconnect.
- `Input.ControlDisplayName("GamepadWest", device.Id)` gives a button label when GLFW's device name identifies
  the controller family. Unknown or virtual devices use generic control names.
- A native host calls `Simulation::SetGamepads(window.Gamepads())` after `TakeEvents()` and before forwarding
  the events to `Simulation::Push`. `ReleaseInput()` clears held controls when input leaves the game. In a system
  or plugin use `step.Input.ForPlayer(2)` (null if unavailable). In automation, `Play.Press` accepts `Device`
  on each control and `Play.Read` includes `Players`, `Devices` and `Rebinding`. For injected pads send the first
  event for each in the desired connection order.

## Building a controls menu

Use `Input.CanRebind("Hit", 1)` to enable the button. Show the prompt in the game's own UI. `Input.Bindings("Hit", 1)` gives the
current slots, including `Id`, `Control`, `Direction` and `Disabled`. Give each slot a distinct Id to keep
overrides when defaults change. Unnamed slots get a name based on the original control.

```lua
function Controls:ChangeHit()
    local problem = Input.BeginRebind { Action = "Hit", Binding = "Pad", Player = 1 }
    self.Listening = problem == ""
    self.Message = self.Listening and "Press a gamepad button" or problem
end

function Controls:Update()
    if not self.Listening then return end
    local result = Input.RebindState()
    if result.Status == "InvalidInput" then
        self.Message = result.Message
    elseif result.Status == "Conflict" then
        self.Message = "Already used by " .. result.OtherAction
        -- Offer Input.ResolveConflict("Swap"), Input.ResolveConflict("Replace") or Input.CancelRebind().
    elseif result.Status ~= "Listening" then
        self.Listening = false
        self.Message = result.Status
    end
end
```

There is one prompt per game. It waits indefinitely unless `Timeout` is positive (in simulation seconds,
including steps while a pause menu is open). Escape or `Input.CancelRebind()` cancels. Bindings keep their
device class; optionally specify `Device` to require one assigned pad. Held controls must return to rest.
The default axis thresholds are 0.65 to capture and 0.25 to release. Pointer motion is ignored during capture.
For a button driven by a stick, `Direction` can select its `Positive` or `Negative` side.

`CanRebind` and `CanClear` default to true. Empty allow lists impose no restriction. Nonempty `AllowedControls`
and `AllowedCategories` must both match when present. Exclusions take priority. `Conflict` can be `Ask` (default),
`Allow`, `Reject`, `Swap` or `Replace`. Only actions in the same `Context` are compared. A shared keyboard
conflict with a different player cannot change that player's settings. Changes take effect on a fixed step.

`Input.SelectProfile(1, "Arcade")` selects or creates a named layout for player 1; each player starts with
`Default`. `Input.SetDeadZone("Move", 0.2, 1)` sets a profile's stick dead zone; read it with
`Input.DeadZone("Move", 1)` on the next step. `Input.ResetBindings(1, "Hit")` restores one action; omit the action to restore all. Call
`Input.SaveBindings()` on Apply. These functions return an empty string on success or an explanation on failure.
The editor uses `PlayInput` beside editor preferences, keyed by project folder. Other hosts pass a per-game user
file to `Simulation`; omit it for isolated tests. Only overrides and profile selections are saved. Assignments
are made anew on launch.
